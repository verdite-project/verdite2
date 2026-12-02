{
  description = "Verdite2: King's Field (US, SLUS-00158) on the King's Field II decomp, development shell";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/64c08a7ca051951c8eae34e3e3cb1e202fe36786";
  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      # The game is built for i686: the decomp's original sources assume 32-bit pointers and longs.
      # Its GL and SDL libraries are the 32-bit ones; the host's 32-bit Mesa driver is used at run time
      # (scripts/run-linux.sh).
      pkgs32 = pkgs.pkgsi686Linux;
    in {
      devShells.${system}.default = (pkgs32.mkShell.override { stdenv = pkgs32.clangStdenv; }) {
        # clang-tools first, and the i686 one: its clang-tidy (scripts/lint.py) is wrapped to find the
        # same standard headers as the compiler.
        packages = [ pkgs32.clang-tools ] ++ (with pkgs; [ cmake ninja pkg-config python3 git doctest ])
          ++ (with pkgs32; [ sdl3 libGL libglvnd ]);
      };
    };
}
