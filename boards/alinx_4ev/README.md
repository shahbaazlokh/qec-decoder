# ALINX 4EV Hardware and Software Build

This directory contains the Vivado project, block design scripts, and standalone Vitis smoke-test application for the QEC decoder on the ALINX 4EV board.

## Requirements

- Vivado 2025.1
- Vitis 2025.1
- A valid Vivado/Vitis license and the ALINX 4EV device files

Source the matching Xilinx environment before building:

```sh
source /media/shahbaaz/xpg_s70_nvme/xilinx_2025_1/2025.1/Vivado/settings64.sh
source /media/shahbaaz/xpg_s70_nvme/xilinx_2025_1/2025.1/Vitis/settings64.sh
```

The Makefile uses `vivado` and `vitis` from `PATH`. Override either tool only when necessary:

```sh
VIVADO=/path/to/Vivado/bin/vivado
VITIS=/path/to/Vitis/bin/vitis
```

## Hardware Build

Run from this directory (`boards/alinx_4ev`):

```sh
make                              # build hardware, then software
make build_hw
```

The plain `make` target builds hardware first and then builds the Vitis software. Use `make build_sw` to rebuild only the software from an existing XSA. Use `make clean` to clean both generated software and hardware state.

To clean generated Vivado state and the exported XSA while preserving the project sources:

```sh
make clean_hw
```

The build generates the bitstream under `hw/qec_alinx_4ev.runs/impl_1/` and exports:
`xsa/qec_alinx_4ev.xsa`.

## Software Workspace and Build

Build the standalone Vitis platform and `qec_hw_test` application after the hardware build:

```sh
make build_sw
```

Clean generated Vitis components without removing the workspace directory:

```sh
make clean_sw
```

The maintained source is `sw/src/main.c`; generated components are placed in `sw/vitis_workspace/`. The application ELF is normally at `sw/vitis_workspace/qec_hw_test/build/qec_hw_test.elf`.

## Optional GUI Commands

```sh
make open_hw
make open_vitis_workspace
```
