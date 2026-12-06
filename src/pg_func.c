#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_http.h>

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

#include <libpq-fe.h>
#include <pg_config_manual.h>

#include "motorpg.h"
#include "pg_func.h"

#include "async.h"

#define PG_TEXTOID 25
#define PG_TEXT_RESULT_FORMAT 0
#define PG_PARAM_BINARY_FORMAT 1

typedef struct {
  PGconn   *conn;
  PGresult *res;
} pg_conn_res;

/*
 * This cleanup handler ensures the pg connection and the result data will always be freed at the
 * end of the request.
 * - It works even when we do return <NGX_CODE> before the end of the function.
 * - It helps tidying up the code, otherwise we would have to cleanup at every error stage.
 */
static void pg_cleanup_handler(void *data) {
  pg_conn_res *pgc = data;
  if (pgc == NULL) {
    return;
  }

  // Always clear the PGresult if it exists
  if (pgc->res) {
    PQclear(pgc->res);
    pgc->res = NULL;
  }

  // Finish the connection if it exists
  if (pgc->conn) {
    PQfinish(pgc->conn);
    pgc->conn = NULL;
  }
}

/* We'll create a query like: "SELECT <func_name>($1,$2,...)". */
static ngx_str_t build_query(ngx_http_request_t *r, motor_conf *mconf) {
  ngx_uint_t nparams = mconf->params->nelts;

  // Calculate length
  // SELECT func()
  static const size_t select_query_base_len = sizeof("SELECT ") -
                                              1 +           // - 1 for the implicit null terminator
                                              NAMEDATALEN + // name of the function
                                              2             // ()
      ;

  // $1, $2, ...., $FUNC_MAX_ARGS
  static const size_t placeholder_max_len =
      1 + // "$" for the placeholder prefix
      log10(FUNC_MAX_ARGS) +
      1 + // According to pg FUNC_MAX_ARGS, there can only be 100 parameters per function max.
          // So the placeholders take the form of $1, $2, ... $100 <- being the max size
          // and "100" is the greatest length for the parameter, which is 3 = log10(100) + 1.
      1   // ',', let's also consider the optional comma separator.
      ;

  size_t len = select_query_base_len + (nparams > 0 ? nparams * placeholder_max_len : 0) +
               1; /* +1 for null terminator */

  // Allocate
  ngx_str_t query_str = {.data = ngx_pnalloc(r->pool, len)};

  if (query_str.data == NULL) {
    return query_str;
  } // this would mean allocation failed, return early

  /* Fill in the query string */
  u_char *tmp = query_str.data;

  /* "SELECT <func_name>(" */
  tmp = ngx_snprintf(tmp, select_query_base_len, "%s%s(", "SELECT ", mconf->func_name.data);

  if (nparams == 0) {
    /* No placeholders: just close "()" */
    *tmp++ = ')';
  } else {
    /* Build placeholders */
    for (size_t i = 1; i <= nparams; i++) {
      tmp = ngx_snprintf(tmp, placeholder_max_len, "$%ui", i);

      if (i < nparams) {
        *tmp++ = ',';
      }
    }
    *tmp++ = ')';
  }

  /* Null-terminate */
  *tmp = '\0';

  /* Compute the real length used */
  query_str.len = tmp - query_str.data;

  return query_str;
}

static ngx_int_t pg_func_respond(ngx_http_request_t *r, PGresult *res) {
  // Assume the function returns a scalar for simplicity
  if (PQntuples(res) != 1 || PQnfields(res) != 1) {
    ngx_log_error(NGX_LOG_ERR, r->connection->log, 0, "PostgreSQL function didn't return a scalar");
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  /* Wrap the result in an ngx_str_t for easy output */
  ngx_str_t response = {
    .data = (u_char *)PQgetvalue(res, 0, 0),
    .len  = PQgetlength(res, 0, 0),
  };

  ngx_log_debug1(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                 PG_FUNC_NAME ": PQgetlength is %uz bytes", response.len);

  /* Set Content-Type to "text/plain" */
  r->headers_out.content_type.len  = sizeof("text/plain") - 1;
  r->headers_out.content_type.data = (u_char *)"text/plain";

  /* Prepare to send the response */
  r->headers_out.status           = NGX_HTTP_OK;
  r->headers_out.content_length_n = response.len;

  // In case a function returns NULL
  if (response.len == 0) {
    r->header_only = 1;
  }
  ngx_int_t ngx_code = ngx_http_send_header(r);
  if (ngx_code == NGX_ERROR || ngx_code > NGX_OK || r->header_only) {
    return ngx_code;
  }

  /* Create a buffer for the response body */
  ngx_buf_t *b = ngx_pcalloc(r->pool, sizeof(ngx_buf_t));
  if (b == NULL) {
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  b->pos      = response.data;
  b->last     = response.data + response.len;
  b->memory   = 1; /* this buffer is in memory */
  b->last_buf = 1; /* this is the last buffer in the chain */

  /* Send the body */
  ngx_code = ngx_http_output_filter(r, &(ngx_chain_t){
                                         .buf = b,
                                       });

  return ngx_code;
}

/*
 * The request handler. We:
 * 1) Check the method.
 * 2) Build a query like "SELECT function_name($1, $2, ...)".
 * 3) Evaluate each parameter via ngx_http_complex_value() to get runtime values.
 * 4) Connect to PostgreSQL, execute, return result as text/plain.
 */
static ngx_int_t pg_func_handler(ngx_http_request_t *r) {
  ngx_int_t ngx_code;

  /* Retrieve the module's location config */
  motor_conf *mconf = ngx_http_get_module_loc_conf(r, NGX_MODULE_NAME);

  /* Only allow GET or HEAD */
  if (!(r->method & (NGX_HTTP_GET | NGX_HTTP_HEAD))) {
    return NGX_HTTP_NOT_ALLOWED;
  }

  /* Discard request body if present, since we don't need it here */
  ngx_code = ngx_http_discard_request_body(r);
  if (ngx_code != NGX_OK) {
    return ngx_code;
  }

  // Prepare param values by evaluating complex values
  ngx_uint_t nparams = mconf->params->nelts; // number of parameters

  const char **paramValues = ngx_palloc(r->pool, sizeof(char *) * nparams);
  if (paramValues == NULL) {
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  int *paramLengths = ngx_palloc(r->pool, sizeof(int) * nparams);
  if (paramLengths == NULL) {
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  int *paramFormats = ngx_palloc(r->pool, sizeof(int) * nparams);
  if (paramFormats == NULL) {
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  Oid *paramTypes = ngx_palloc(r->pool, sizeof(int) * nparams);
  if (paramTypes == NULL) {
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  ngx_http_complex_value_t *params = mconf->params->elts;

  for (size_t i = 0; i < nparams; i++) {
    ngx_str_t value;

    if (ngx_http_complex_value(r, &params[i], &value) != NGX_OK) {
      return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    paramValues[i]  = (const char *)value.data;
    paramTypes[i]   = PG_TEXTOID;
    paramLengths[i] = value.len;
    paramFormats[i] = PG_PARAM_BINARY_FORMAT;
  }

  // Create an entry to cleanup later with its handler
  ngx_http_cleanup_t *cleanup =
      ngx_http_cleanup_add(r, 0); // 0 because no data size is allocated at this stage
  if (cleanup == NULL) {
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  pg_conn_res *pgc = ngx_pcalloc(r->pool, sizeof(pg_conn_res));
  if (pgc == NULL) {
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  cleanup->data    = pgc;
  cleanup->handler = pg_cleanup_handler;

  pgc->conn = PQconnectStart(
      ""); // picks the env vars automatically since Nginx passed them down to the worker

  if (pgc->conn == NULL || PQstatus(pgc->conn) == CONNECTION_BAD) {
    ngx_log_error(NGX_LOG_ERR, r->connection->log, 0, PG_FUNC_NAME ": PQconnectStart failed %s",
                  pgc->conn ? PQerrorMessage(pgc->conn) : "no connection");
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  PostgresPollingStatusType status = PGRES_POLLING_FAILED;

  // We follow the procedure mentioned on the docs to establish connection:
  // > Continue this loop until PQconnectPoll(conn) returns PGRES_POLLING_FAILED, indicating the
  // connection procedure has failed, or PGRES_POLLING_OK, indicating the connection has been
  // successfully made. >
  // https://www.postgresql.org/docs/current/libpq-connect.html#LIBPQ-PQCONNECTSTARTPARAMS
  do {
    // Get the connection socket, according to
    // https://www.postgresql.org/docs/current/libpq-status.html#LIBPQ-PQSOCKET this can change
    // during connection. This due to retrying connection with another address.
    int fd = PQsocket(pgc->conn);
    if (fd < 0) {
      ngx_log_error(NGX_LOG_ERR, r->connection->log, 0, PG_FUNC_NAME ": PQsocket failed");
      return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    status = PQconnectPoll(pgc->conn);

    ngx_log_debug1(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                   PG_FUNC_NAME ": PQconnectPoll returned %s", pg_polling_status_string(status));

    // PQsocketPoll makes the worker sleep until the socket is ready.
    // Doing PQsocketPoll(fd, 1, 1, ..) will also work but it'd make the loop spin more due to
    // the socket being writable while the response hasn't arrived yet. So we only wait for a single
    // event at a time. -1 is waiting indefinitely.
    int ready =
        PQsocketPoll(fd, status == PGRES_POLLING_READING, status == PGRES_POLLING_WRITING, -1);

    if (ready < 0) {
      // PQsocketPoll mentions < 0 can also occur for an interrupt besides an error, so just
      // continue in case of interrupt.
      if (ngx_errno == NGX_EINTR) {
        continue;
      }
      ngx_log_error(NGX_LOG_ERR, r->connection->log, ngx_errno,
                    PG_FUNC_NAME ": PQsocketPoll failed");
      return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

  } while (status == PGRES_POLLING_READING || status == PGRES_POLLING_WRITING);

  if (status != PGRES_POLLING_OK) {
    ngx_log_error(NGX_LOG_ERR, r->connection->log, 0, "PQconnectPoll failed: %s",
                  PQerrorMessage(pgc->conn));
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  // Build the query string
  ngx_str_t query_str = build_query(r, mconf);
  if (query_str.data == NULL) {
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  // set non-blocking so next PQ* calls are async
  if (PQsetnonblocking(pgc->conn, 1) != 0) {
    ngx_log_error(NGX_LOG_ERR, r->connection->log, 0, "PQsetnonblocking failed: %s",
                  PQerrorMessage(pgc->conn));
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  // Execute the query
  if (PQsendQueryParams(pgc->conn, (const char *)query_str.data, nparams, paramTypes, paramValues,
                        paramLengths, paramFormats, PG_TEXT_RESULT_FORMAT) < 0) {
    ngx_log_error(NGX_LOG_ERR, r->connection->log, 0, "PQsendQueryParams failed: %s",
                  PQerrorMessage(pgc->conn));
    return NGX_HTTP_INTERNAL_SERVER_ERROR;
  }

  PGconn *conn = pgc->conn;

  // A PGconn has two essential buffers, the outBuffer and the inBuffer.
  // Our job up next is to send the data from the outBuffer to the socket and
  // receive the data from the socket to the inBuffer
  while (true) {
    // move bytes out of the outBuffer to the socket
    int flush_status = PQflush(conn);

    // decide next action according to the flush conditions
    pg_async_q_action action = pg_query_next_action(conn, flush_status);

    ngx_log_debug1(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                   PG_FUNC_NAME ": next query action is %s", pg_async_q_action_string(action));

    switch (action) {
    case PG_ASYNC_FLUSH_FAILED:
      ngx_log_error(NGX_LOG_ERR, r->connection->log, 0, "PQflush failed: %s", PQerrorMessage(conn));
      return NGX_HTTP_INTERNAL_SERVER_ERROR;

    case PG_ASYNC_GET_RESULT: {
      PGresult *res = PQgetResult(conn);
      ngx_log_debug1(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                     PG_FUNC_NAME ": PQgetResult returned %s", res ? PQresStatus(PQresultStatus(res)):"no more results");
      if (res != NULL) {
        pgc->res = res;
      }
      if (pgc->res == NULL || PQresultStatus(pgc->res) != PGRES_TUPLES_OK) {
        ngx_log_error(NGX_LOG_ERR, r->connection->log, 0, "PostgreSQL query failed: %s",
                      pgc->res ? PQresultErrorMessage(pgc->res) : "no result");
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
      }
      // finished getting the result
      if (res == NULL) {
        return pg_func_respond(r, pgc->res);
      }
      // As per the docs:
      // > PQgetResult must be called repeatedly until it returns a null pointer, indicating that the command is done.
      // > https://www.postgresql.org/docs/19/libpq-async.html#LIBPQ-PQGETRESULT
      // So we take advantage of our outer loop to keep doing that.
      break;
    }

    case PG_ASYNC_WAIT_READ_READY:
    case PG_ASYNC_WAIT_WRITE_OR_READ_READY: {
      // this is the same socket as the one established in the connection
      int fd = PQsocket(conn);

      // We always wait for read because as stated by the manual:
      // > It is necessary to check for read-ready and drain the input with PQconsumeInput, because
      // the server can block trying to send us data, e.g., NOTICE messages, > and won't read our
      // data until we read its. > https://www.postgresql.org/docs/19/libpq-async.html#LIBPQ-PQFLUSH
      // This behavior is not tested as there was no easy way to reproduce waiting for NOTICE
      // messages.
      bool wait_for_read = true;
      int  ready = PQsocketPoll(fd, wait_for_read, action == PG_ASYNC_WAIT_WRITE_OR_READ_READY, -1);
      if (ready < 0) {
        if (ngx_errno == NGX_EINTR) {
          continue;
        }
        ngx_log_error(NGX_LOG_ERR, r->connection->log, ngx_errno,
                      PG_FUNC_NAME ": PQsocketPoll failed");
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
      }

      // move bytes out of the socket to the inBuffer
      if (PQconsumeInput(conn) < 1) {
        ngx_log_error(NGX_LOG_ERR, r->connection->log, 0, "PQconsumeInput failed: %s",
                      PQerrorMessage(conn));
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
      }
      break;
    }
    }
  }
}

/*
 * This is the directive parsing function. When Nginx sees:
 *
 *   pg_func <function_name> <positional_param1> <positional_param2> ...
 *
 * it calls this. We store <function_name> separately, then compile each
 * subsequent param into a complex value.
 */
char *pg_func_parse(ngx_conf_t *cf, ngx_command_t *cmd, void *conf) {
  motor_conf *mconf = conf;

  // Only works during reload not at startup, see https://github.com/nginx/nginx/pull/2080
  ngx_conf_log_error(NGX_LOG_DEBUG, cf, 0, "%V: parsing directive with %ui elements", &cmd->name,
                     cf->args->nelts);

  /* Check if pg_func was already set in this location */
  /* This is a bit of a trick playing on the fact that Nginx will call a single
     motor_create_loc_conf function for two pg_func_parse, so the mconf will have a previous
     non-zero value. */
  if (mconf->func_name.len != 0) {
    return "is duplicated";
  }

  // cf->args->nelts is the total number of tokens on this line,
  // including the directive name itself ("pg_func").
  // [0] = "pg_func"
  // [1] = function name
  // [2..] = positional parameters
  ngx_str_t *value = cf->args->elts;

  /* The first argument after "pg_func" is the function name */
  mconf->func_name = value[1];

  if (mconf->func_name.len > NAMEDATALEN) {
    ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                       "The function name specified in the \"%s\" directive exceeds the allowed "
                       "number of characters (%d max): %V",
                       PG_FUNC_NAME, NAMEDATALEN, &mconf->func_name);
    return NGX_CONF_ERROR;
  }

  if (cf->args->nelts - 2 > FUNC_MAX_ARGS) {
    ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                       "The number of arguments specified in the \"%s\" directive exceeds the "
                       "allowed number (%d max): %d",
                       PG_FUNC_NAME, FUNC_MAX_ARGS, cf->args->nelts - 2);
    return NGX_CONF_ERROR;
  }

  /* For each subsequent argument, compile it into a complex value */
  for (size_t i = 2; i < cf->args->nelts; i++) {
    ngx_http_complex_value_t *cv = ngx_array_push(mconf->params);
    if (cv == NULL) {
      return NGX_CONF_ERROR;
    }

    if (ngx_http_compile_complex_value(&(ngx_http_compile_complex_value_t){
          .cf            = cf,
          .value         = &value[i], /* e.g., $arg_name */
          .complex_value = cv,
        }) != NGX_OK) {
      ngx_conf_log_error(NGX_LOG_EMERG, cf, 0, "Failed to compile complex value for param \"%V\"",
                         &value[i]);
      return NGX_CONF_ERROR;
    }
  }

  /* Register our handler for this location */
  {
    ngx_http_core_loc_conf_t *clcf = ngx_http_conf_get_module_loc_conf(cf, ngx_http_core_module);
    clcf->handler                  = pg_func_handler;
  }

  return NGX_CONF_OK;
}
