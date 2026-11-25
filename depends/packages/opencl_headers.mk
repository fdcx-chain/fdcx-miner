package=opencl_headers
$(package)_version=2026.05.29
$(package)_download_path=https://github.com/KhronosGroup/OpenCL-Headers/archive/refs/tags
$(package)_download_file=v$($(package)_version).tar.gz
$(package)_file_name=OpenCL-Headers-$($(package)_version).tar.gz
$(package)_sha256_hash=d9e6c48357de5002da11ce45de600e0c3ffe6ab4f628a3b9fe2b38603161658a
$(package)_build_subdir=build

define $(package)_set_vars
  $(package)_config_opts := -DBUILD_TESTING=OFF -DOPENCL_HEADERS_BUILD_TESTING=OFF
endef

define $(package)_config_cmds
  $($(package)_cmake) -S .. -B .
endef

define $(package)_stage_cmds
  $(MAKE) DESTDIR=$($(package)_staging_dir) install
endef

define $(package)_postprocess_cmds
  rm -rf share
endef
