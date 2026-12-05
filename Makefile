.ONESHELL: # enables `cd` inside a target to work normally https://stackoverflow.com/a/30590240/4692662

NGX_BUILD_DIR=nginx/objs

NGX_BIN=$(NGX_BUILD_DIR)/nginx

NGX_MODULE_NAME=motorpg

NGX_MODULE_LIBS=$(shell pkg-config --libs-only-l libpq) -lgcov

NGX_MODULE_INCS=$(shell pkg-config --cflags-only-I libpq)

MODULE_SRC=$(wildcard src/*.c)

MODULE_HEADERS=$(wildcard src/*.h)

CFLAGS=-Werror -D NGX_MODULE_NAME=$(NGX_MODULE_NAME)

CFLAGS_MODULE=-Wall -Wextra -Werror -D NGX_MODULE_NAME=$(NGX_MODULE_NAME) --coverage

module_dynamic_lib=$(NGX_BUILD_DIR)/$(NGX_MODULE_NAME).so

load_module_ngx_directive="load_module $(realpath .)/$(module_dynamic_lib);"

build: $(NGX_BIN) $(module_dynamic_lib)

$(NGX_BIN): config
	cd nginx
	./auto/configure --with-debug --with-compat --add-dynamic-module=..
	$(MAKE) -f objs/Makefile CFLAGS='$(CFLAGS)' binary

config: config.in
	sed "s/@NGX_MODULE_NAME@/$(NGX_MODULE_NAME)/g" config.in > config
	sed -i 's~@MODULE_SRC@~$(addprefix $$ngx_addon_dir/,$(MODULE_SRC))~g' config
	sed -i 's~@MODULE_HEADERS@~$(addprefix $$ngx_addon_dir/,$(MODULE_HEADERS))~g' config
	sed -i 's~@NGX_MODULE_LIBS@~$(NGX_MODULE_LIBS)~g' config
	sed -i 's~@NGX_MODULE_INCS@~$(NGX_MODULE_INCS)~g' config

$(module_dynamic_lib): $(NGX_BIN) $(MODULE_SRC) $(MODULE_HEADERS)
	cd nginx
	$(MAKE) CFLAGS='$(CFLAGS_MODULE)' modules

.PHONY: start
start: $(NGX_BIN) $(module_dynamic_lib)
	./$(NGX_BIN) -g $(load_module_ngx_directive) -p nix/nginx-local -e stderr

.PHONY: reload
reload: $(NGX_BIN) $(module_dynamic_lib)
	./$(NGX_BIN) -g $(load_module_ngx_directive) -p nix/nginx-local -e stderr -s reload

.PHONY: test
test: $(NGX_BIN) $(module_dynamic_lib)
	TEST_NGINX_GLOBALS=$(load_module_ngx_directive) TEST_NGINX_BINARY=$(realpath ./$(NGX_BIN)) pytest -v test/*

NGX_ADDON_DIR=$(NGX_BUILD_DIR)/addon

.PHONY: coverage
coverage: $(NGX_BIN) $(module_dynamic_lib)
	set -euo pipefail
	lcov --zerocounters --directory "$(NGX_ADDON_DIR)"
	$(MAKE) test
	lcov --capture --directory "$(NGX_ADDON_DIR)" --include '$(CURDIR)/src/*' --output-file "$(NGX_ADDON_DIR)/lcov.info"
	genhtml "$(NGX_ADDON_DIR)/lcov.info" --output-directory "$(NGX_ADDON_DIR)"
	printf '\nTo see the results, visit file://%s on your browser\n\n' "$(abspath $(NGX_ADDON_DIR)/index.html)"

.PHONY: clean
clean:
	rm -rf $(NGX_BUILD_DIR) && rm -rf config

.PHONY: watch
watch:
	find . -type f \( -name '*.c' -o -name '*.h' \) | entr -dr $(MAKE) start

.PHONY: style
style:
	clang-format -i src/*

.PHONY: style-check
style-check:
	clang-format -i src/*
	git diff-index --exit-code HEAD -- '*.c'
