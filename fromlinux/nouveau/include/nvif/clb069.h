/*
 * FreeTNU: a buffer the GPU reports its page faults in
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_CLB069_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_CLB069_H
struct nvif_clb069_v0 {
	__u8  version;
	__u8  pad01[3];
	__u32 entries;
	__u32 get;
	__u32 put;
};

union nvif_clb069_event_args {
	struct nvif_clb069_event_vn {
	} vn;
};
#endif
