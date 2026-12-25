#!/usr/bin/env python3
"""Build the ALINX 4EV QEC bare-metal application with Vitis."""

import argparse
import sys
from pathlib import Path

import vitis


APP_NAME = "qec_hw_test"
PLATFORM_NAME = "qec_alinx_4ev_platform"
DOMAIN_NAME = "standalone_psu_cortexa53_0"
CPU_NAME = "psu_cortexa53_0"


def get_component(client, name):
    try:
        return client.get_component(name=name)
    except Exception:
        return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--rebuild-platform",
        action="store_true",
        help="rebuild the platform even when its XPFM already exists",
    )
    args = parser.parse_args()

    sw_dir = Path(__file__).resolve().parents[1]
    project_dir = sw_dir.parent
    workspace_dir = sw_dir / "vitis_workspace"
    source_dir = sw_dir / "src"
    xsa_file = project_dir / "xsa" / "qec_alinx_4ev.xsa"
    xpfm_file = (
        workspace_dir / PLATFORM_NAME / "export" / PLATFORM_NAME / f"{PLATFORM_NAME}.xpfm"
    )
    elf_file = workspace_dir / APP_NAME / "build" / f"{APP_NAME}.elf"
    source_files = sorted(
        path for path in source_dir.iterdir() if path.suffix in {".c", ".h"}
    )

    if not source_files:
        raise FileNotFoundError(f"No maintained C sources found in {source_dir}")
    if not xsa_file.is_file():
        raise FileNotFoundError(
            f"Hardware XSA not found: {xsa_file}. Run 'make build_hw' first."
        )

    client = vitis.create_client()
    try:
        client.set_workspace(path=str(workspace_dir))

        platform = get_component(client, PLATFORM_NAME)
        created_platform = False
        if platform is None:
            print(f"Creating platform from {xsa_file}")
            advanced_options = client.create_advanced_options_dict(dt_overlay="0")
            client.create_platform_component(
                name=PLATFORM_NAME,
                hw_design=str(xsa_file),
                os="standalone",
                cpu=CPU_NAME,
                domain_name=DOMAIN_NAME,
                generate_dtb=False,
                advanced_options=advanced_options,
                architecture="64-bit",
                compiler="gcc",
            )
            created_platform = True
            platform = get_component(client, PLATFORM_NAME)
            if platform is None:
                raise RuntimeError("Vitis did not create the platform component")

        if created_platform or args.rebuild_platform or not xpfm_file.is_file():
            print("Building platform")
            platform.build()
        else:
            print(f"Using existing platform: {xpfm_file}")

        if not xpfm_file.is_file():
            raise RuntimeError(f"Platform build did not produce {xpfm_file}")

        app = get_component(client, APP_NAME)
        if app is None:
            print(f"Creating application component: {APP_NAME}")
            client.create_app_component(
                name=APP_NAME,
                platform=str(xpfm_file),
                domain=DOMAIN_NAME,
                template="empty_application",
            )
            app = get_component(client, APP_NAME)
            if app is None:
                raise RuntimeError("Vitis did not create the application component")

        app.import_files(
            from_loc=str(source_dir),
            files=[path.name for path in source_files],
            dest_dir_in_cmp="src",
        )
        print(f"Imported {len(source_files)} maintained source files")

        print("Building application")
        result = app.build()
        if not elf_file.is_file():
            raise RuntimeError(
                f"Application build returned {result!r} but did not produce {elf_file}"
            )
        print(f"ELF: {elf_file}")
    finally:
        vitis.dispose()


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(1)
