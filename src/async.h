#ifndef __ASYNC_H__
#define __ASYNC_H__

static inline const char *pg_polling_status_string(PostgresPollingStatusType status) {
  switch (status) {
  case PGRES_POLLING_FAILED : return "PGRES_POLLING_FAILED";
  case PGRES_POLLING_READING: return "PGRES_POLLING_READING";
  case PGRES_POLLING_WRITING: return "PGRES_POLLING_WRITING";
  case PGRES_POLLING_OK     : return "PGRES_POLLING_OK";
  case PGRES_POLLING_ACTIVE : return "PGRES_POLLING_ACTIVE";
  }

  __builtin_unreachable();
}

// async query action
typedef enum {
  PG_ASYNC_FLUSH_FAILED,
  PG_ASYNC_WAIT_WRITE_OR_READ_READY,
  PG_ASYNC_WAIT_READ_READY,
  PG_ASYNC_GET_RESULT,
} pg_async_q_action;

static inline const char *pg_async_q_action_string(pg_async_q_action action) {
  switch (action) {
  case PG_ASYNC_FLUSH_FAILED            : return "PG_ASYNC_FLUSH_FAILED";
  case PG_ASYNC_WAIT_WRITE_OR_READ_READY: return "PG_ASYNC_WAIT_WRITE_OR_READ_READY";
  case PG_ASYNC_WAIT_READ_READY         : return "PG_ASYNC_WAIT_READ_READY";
  case PG_ASYNC_GET_RESULT              : return "PG_ASYNC_GET_RESULT";
  }

  __builtin_unreachable();
}

// The logic mostly comes from the manual
// https://www.postgresql.org/docs/19/libpq-async.html#LIBPQ-PQFLUSH
static pg_async_q_action pg_query_next_action(PGconn *conn, int flush_status) {
  switch (flush_status) {
  // error on PQflush
  case -1: return PG_ASYNC_FLUSH_FAILED;
  // Once PQflush returns 0, wait for the socket to be read-ready and then read the response...
  case 0 : return PQisBusy(conn) ? PG_ASYNC_WAIT_READ_READY : PG_ASYNC_GET_RESULT;
  // If it returns 1, wait for the socket to become read- or write-ready.
  case 1 : return PG_ASYNC_WAIT_WRITE_OR_READ_READY;
  }

  __builtin_unreachable();
}

#endif /* __ASYNC_H__ */
