with import (builtins.fetchTarball {
  name = "26.11";
  url = "https://github.com/NixOS/nixpkgs/archive/refs/tags/26.11.tar.gz";
}) {};
mkShell {
  buildInputs =
  let
    supportedPgVersions = [
      postgresql_15
      postgresql_16
      postgresql_17
      postgresql_18
      postgresql_19
    ];
  in
    [
      openssl zlib pcre2 libxml2 libxslt perl
      postgresql_19
      pkg-config
      entr
      python3
      python3.pkgs.pytest
      python3.pkgs.requests
      lcov
      clang-tools
    ] ++ map (postgresql: callPackage ./nix/postgres/pgScript.nix { inherit postgresql; }) supportedPgVersions;

  shellHook = ''
    export HISTFILE=.history
  '';
}
