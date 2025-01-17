#ifndef __MOTORPG_H__
#define __MOTORPG_H__

/*
 * Holds the function name and an array of positional parameters,
 * each parameter being a complex value (so it can handle variables).
 */
typedef struct {
    ngx_str_t    func_name;
    ngx_array_t  *params;   /* array of ngx_http_complex_value_t */
} motor_conf;

extern ngx_module_t NGX_MODULE_NAME;

#endif /* __MOTORPG_H__ */
