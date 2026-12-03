with import (builtins.fetchTarball {
  name = "24.05";
  url = "https://github.com/NixOS/nixpkgs/archive/refs/tags/24.05.tar.gz";
  sha256 = "sha256:1lr1h35prqkd1mkmzriwlpvxcb34kmhc9dnr48gkm8hh089hifmx";
}) {};
mkShell {
  buildInputs =
  let
    supportedPgVersions = [
      postgresql_12
      postgresql_13
      postgresql_14
      postgresql_15
      postgresql_16
    ];
  in
    [
      openssl zlib pcre libxml2 libxslt perl
      (map (x: callPackage ./nix/postgres/pgScript.nix { postgresql = x;}) supportedPgVersions)
      postgresql_16
      pkg-config
      entr
      python3
      python3.pkgs.pytest
      python3.pkgs.requests
      lcov
    ];

  shellHook = ''
    export HISTFILE=.history
  '';
}
