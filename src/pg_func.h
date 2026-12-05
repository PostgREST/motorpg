#ifndef __PG_FUNC_H__
#define __PG_FUNC_H__

char *pg_func_parse(ngx_conf_t *cf, ngx_command_t *cmd, void *conf);

#define PG_FUNC_NAME "pg_func"

// This is a macro because exporting a const fails compilation
#define pg_func_command                                                                            \
  {ngx_string(PG_FUNC_NAME), /* This directive can appear in a location block, takes at least 1    \
                                arg (func name) and more */                                        \
   NGX_HTTP_LOC_CONF | NGX_CONF_1MORE, pg_func_parse, NGX_HTTP_LOC_CONF_OFFSET, 0, NULL}

#endif /* __PG_FUNC_H__ */
