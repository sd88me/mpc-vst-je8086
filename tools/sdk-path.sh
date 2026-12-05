# Source from the project root. This is the SDK 1.1 release plus its upstream version-file fix.
SDK_REVISION=c2a720c87dd68cec2d95fe0382099f9b279c3707
SDK="${MPC_SDK:-$PWD/build/deps/mpc-plugin-builder-sdk}"
if [ ! -f "$SDK/framework/mpc_plugin.h" ] || [ ! -f "$SDK/VERSION" ] ||
   [ "$(tr -d '\r\n' < "$SDK/VERSION")" != 1.1 ]; then
  printf 'MPC Plugin SDK 1.1 required at %s. See README.md for revision %s.\n' "$SDK" "$SDK_REVISION" >&2
  exit 1
fi
SDK="$(cd "$SDK" && pwd)"
if [ -z "${MPC_SDK:-}" ] && [ "$(git -C "$SDK" rev-parse HEAD 2>/dev/null)" != "$SDK_REVISION" ]; then
  printf 'Check out MPC Plugin SDK 1.1 revision %s in %s, or set MPC_SDK to an explicit 1.1 checkout.\n' "$SDK_REVISION" "$SDK" >&2
  exit 1
fi
