/*
 * FreeTNU: shared virtual memory, which there is none of here
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NOUVEAU_SVM_H
#define _FREETNU_NOUVEAU_NOUVEAU_SVM_H
#include <drm/drm_device.h>
struct drm_file;
struct nouveau_drm;
struct nouveau_svmm;

static inline void nouveau_svm_init(struct nouveau_drm *drm) { }
static inline void nouveau_svm_fini(struct nouveau_drm *drm) { }
static inline void nouveau_svm_suspend(struct nouveau_drm *drm) { }
static inline void nouveau_svm_resume(struct nouveau_drm *drm) { }

static inline int nouveau_svmm_init(struct drm_device *dev, void *argv, struct drm_file *file) { return -ENOSYS; }
static inline int nouveau_svmm_bind(struct drm_device *dev, void *argv, struct drm_file *file) { return -ENOSYS; }
static inline int nouveau_svmm_join(struct nouveau_svmm *svmm, u64 inst) { return 0; }
static inline void nouveau_svmm_part(struct nouveau_svmm *svmm, u64 inst) { }
static inline void nouveau_svmm_fini(struct nouveau_svmm **psvmm) { }
#endif
