# freetnu-bsd

The C code of [FreeTNU](https://github.com/tnuproject/freetnu): drivers from the
BSDs, and the layer that lets them run on its kernel, which is written in Rust.
FreeTNU has this repository as the submodule `kernel/compat/bsd`.

| Directory | What it is |
|---|---|
| `dev/`, `net80211/`, `sys/`, `kern/`, ... | files of OpenBSD's `sys/`, in the same places. Changes are inside `#ifdef __FreeTNU__` |
| `dev/pci/drm/` | OpenBSD's DRM: Intel, Radeon and AMDGPU graphics |
| `fromlinux/` | Linux's `xe` driver (Intel graphics from Lunar Lake on), `nouveau` (NVIDIA) and `virtio` (virtio-gpu, the display of virtual machines). Only files with the MIT licence, and for virtio its BSD headers; headers of nouveau that name no licence are written anew |
| `freebsd/` | FreeBSD's drivers for ten families of servers' and clouds' network cards (`freebsd/SYNC`), and what takes the place of FreeBSD's kernel for them |
| `freetnu/` | FreeTNU's own part: OpenBSD's kernel interfaces (memory, interrupts, bus access, sleeping, firmware) on top of the Rust kernel |
| `arm/` | headers that take the place of those of the same name on 64-bit ARM (network, Wi-Fi and USB drivers; not the graphics) |
| `freetnu/conf/FREETNU` | which drivers are built |
| `freetnu/gen/` | written by `tools/bsd_config.py` in the main repository |

`SYNC` and `dev/pci/drm/SYNC` name the OpenBSD commit the files come from.
`tools/bsd_sync.py` and `tools/drm_sync.py` in the main repository bring in a
newer one. `fromlinux/SYNC` and `tools/linux_sync.py` do the same for Linux's files.

This is not built alone. In a checkout of FreeTNU:

```
git submodule update --init
cd kernel && cargo build --release
```

## Licences

Every file from OpenBSD and FreeBSD keeps its own copyright and licence at its top (BSD, ISC
or MIT; a few drivers offer BSD or GPL, and are used under BSD). The files from
Linux are MIT; files that are only GPL are not here. The files in
`freetnu/` are under the licence in [LICENSE](LICENSE).
