#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_http.h>
#include <libpq-fe.h>
#include <stdlib.h>

#include "motorpg.h"
#include "pg_func.h"

static ngx_command_t commands[] = {
    pg_func_command,
    ngx_null_command
};

static void *
motor_create_loc_conf(ngx_conf_t *cf)
{
    motor_conf *conf = ngx_pcalloc(cf->pool, sizeof(motor_conf));

    if (conf == NULL) {
        return NGX_CONF_ERROR;
    }

    /*
     * We store the parameters in an ngx_array_t of ngx_http_complex_value_t
     * so each parameter (like $arg_name) can be evaluated at runtime.
     */
    conf->params = ngx_array_create(cf->pool, 2, sizeof(ngx_http_complex_value_t));
    if (conf->params == NULL) {
        return NGX_CONF_ERROR;
    }

    return conf;
}

ngx_module_t NGX_MODULE_NAME = {
    NGX_MODULE_V1,
    &(ngx_http_module_t){
      .create_loc_conf = motor_create_loc_conf
    },
    commands,
    NGX_HTTP_MODULE,
    NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    NGX_MODULE_V1_PADDING
};
