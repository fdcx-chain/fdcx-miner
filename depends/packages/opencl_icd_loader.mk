package=opencl_icd_loader
$(package)_version=2026.05.29
$(package)_download_path=https://github.com/KhronosGroup/OpenCL-ICD-Loader/archive/refs/tags
$(package)_download_file=v$($(package)_version).tar.gz
$(package)_file_name=OpenCL-ICD-Loader-$($(package)_version).tar.gz
$(package)_sha256_hash=48fd0c5181db7cd046f4f731d5955694892e10998d49d09ee0d997e7e04fd939
$(package)_dependencies=opencl_headers
$(package)_build_subdir=build

# Only for linking: the miner loads the OpenCL library of the GPU driver at run time
# (libOpenCL.so.1, OpenCL.dll), this one is never shipped.
define $(package)_set_vars
  $(package)_config_opts := -DCMAKE_BUILD_TYPE=None -DBUILD_SHARED_LIBS=ON
  $(package)_config_opts += -DBUILD_TESTING=OFF -DOPENCL_ICD_LOADER_BUILD_TESTING=OFF
  $(package)_config_opts += -DENABLE_OPENCL_LAYERINFO=OFF
  $(package)_config_opts += -DOPENCL_ICD_LOADER_HEADERS_DIR=$(host_prefix)/include
endef

define $(package)_config_cmds
  $($(package)_cmake) -S .. -B .
endef

define $(package)_build_cmds
  $(MAKE)
endef

define $(package)_stage_cmds
  $(MAKE) DESTDIR=$($(package)_staging_dir) install
endef

define $(package)_postprocess_cmds
  rm -rf share lib/pkgconfig
endef
