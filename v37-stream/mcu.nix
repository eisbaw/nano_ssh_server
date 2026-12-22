# mcu.nix - the ARM GNU toolchain (arm-none-eabi-gcc with newlib-nano) for
# v37-stream/mcu_size.sh:  nix-shell v37-stream/mcu.nix --run "make -C v37-stream mcu-size"
#
# Not part of the development shell (shell.nix): it is large and only
# this one measurement uses it.  Same nixpkgs revision as shell.nix.
let
  pkgs = import (builtins.fetchTarball {
    # Pinned to nixos-24.11 (2024-11-30), as shell.nix
    url = "https://github.com/nixos/nixpkgs/archive/057f63b6dc1a2c67301286152eb5af20747a9cb4.tar.gz";
    sha256 = "17srzd2vif6if6mq6k5prd2kw7zhfnh6bg8ywgz28xj99rvgg4xz";
  }) {};
in pkgs.mkShell {
  # ARM's 13.3.rel1 binaries: the same GCC major version as the published
  # numbers (13.2.1), where the default gcc-arm-embedded is 12.3.rel1.
  buildInputs = [ pkgs.gcc-arm-embedded-13 pkgs.gnumake ];
}
