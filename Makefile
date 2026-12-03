.ONESHELL: # enables `cd` inside a target to work normally https://stackoverflow.com/a/30590240/4692662

NGX_MODULE_NAME=motorpg

NGX_MODULE_LIBS=$(shell pkg-config --libs-only-l libpq)

NGX_MODULE_INCS=$(shell pkg-config --cflags-only-I libpq)

MODULE_SRC=$(wildcard src/*.c)

MODULE_HEADERS=$(wildcard src/*.h)

CFLAGS=-Werror -D NGX_MODULE_NAME=$(NGX_MODULE_NAME)

CFLAGS_MODULE=-Wall -Wextra -Werror -D NGX_MODULE_NAME=$(NGX_MODULE_NAME)

module_dynamic_lib=nginx/objs/$(NGX_MODULE_NAME).so

load_module_ngx_directive="load_module $(realpath .)/$(module_dynamic_lib);"

build: nginx/objs/nginx $(module_dynamic_lib)

nginx/objs/nginx: config
	cd nginx
	./auto/configure --with-debug --with-compat --add-dynamic-module=..
	$(MAKE) CFLAGS='$(CFLAGS)'

config: config.in
	sed "s/@NGX_MODULE_NAME@/$(NGX_MODULE_NAME)/g" config.in > config
	sed -i 's~@MODULE_SRC@~$(addprefix $$ngx_addon_dir/,$(MODULE_SRC))~g' config
	sed -i 's~@MODULE_HEADERS@~$(addprefix $$ngx_addon_dir/,$(MODULE_HEADERS))~g' config
	sed -i 's~@NGX_MODULE_LIBS@~$(NGX_MODULE_LIBS)~g' config
	sed -i 's~@NGX_MODULE_INCS@~$(NGX_MODULE_INCS)~g' config

$(module_dynamic_lib): $(MODULE_SRC) $(MODULE_HEADERS)
	cd nginx
	$(MAKE) CFLAGS='$(CFLAGS_MODULE)' modules

start: nginx/objs/nginx nginx/objs/$(NGX_MODULE_NAME).so
	./nginx/objs/nginx -g $(load_module_ngx_directive) -p nix/nginx-local -e stderr

.PHONY: reload
reload:
	./nginx/objs/nginx -g $(load_module_ngx_directive) -p nix/nginx-local -e stderr -s reload

.PHONY: test
test: nginx/objs/nginx nginx/objs/$(NGX_MODULE_NAME).so
	TEST_NGINX_GLOBALS=$(load_module_ngx_directive) TEST_NGINX_BINARY=$(realpath ./nginx/objs/nginx) pytest -v test/*

clean:
	rm -rf nginx/objs && rm -rf config

watch:
	find . -type f \( -name '*.c' -o -name '*.h' \) | entr -dr $(MAKE) start
