{
  description = "Verdite2: King's Field (US, SLUS-00158) on the King's Field II decomp, development shell";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/64c08a7ca051951c8eae34e3e3cb1e202fe36786";
  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      # The game is built for i686: the decomp's original sources assume 32-bit pointers and longs.
      # Its SDL library is the 32-bit one; the host's 32-bit Vulkan loader and drivers are used at run time
      # (scripts/run-linux.sh).
      pkgs32 = pkgs.pkgsi686Linux;
      # A shell that builds for target's word size.
      shell = target: (target.mkShell.override { stdenv = target.clangStdenv; }) {
        # clang-tools first, and the target's: its clang-tidy (scripts/lint.py) is wrapped to find the
        # same standard headers as the compiler.
        packages = [ target.clang-tools ] ++ (with pkgs; [ cmake ninja pkg-config python3 git doctest glslang ])
          ++ (with target; [ sdl3 vulkan-headers vulkan-memory-allocator vulkan-volk vk-bootstrap ]);
        # The game loads the host's Vulkan loader and drivers (scripts/run-linux.sh); the validation layers
        # (KF_VK_VALIDATION=1) come from here.
        VK_LAYER_PATH = "${target.vulkan-validation-layers}/share/vulkan/explicit_layer.d";
      };
    in {
      devShells.${system} = {
        default = shell pkgs;
        # The reference build with the console's 32-bit pointers (preset linux32).
        ilp32 = shell pkgs32;
      };
    };
}
