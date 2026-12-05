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

#endif /* __ASYNC_H__ */
