package=jsoncpp
$(package)_version=1.9.8
$(package)_download_path=https://github.com/open-source-parsers/jsoncpp/archive/refs/tags
$(package)_download_file=$($(package)_version).tar.gz
$(package)_file_name=$(package)-$($(package)_version).tar.gz
$(package)_sha256_hash=51828cf3574281d2b79ec2a1c56a9e4c20cc1103711321ea96384cffb8d2d904
$(package)_build_subdir=build

define $(package)_set_vars
  $(package)_config_opts := -DCMAKE_BUILD_TYPE=None
  $(package)_config_opts += -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_OBJECT_LIBS=OFF
  $(package)_config_opts += -DJSONCPP_WITH_TESTS=OFF -DJSONCPP_WITH_POST_BUILD_UNITTEST=OFF
  $(package)_config_opts += -DJSONCPP_WITH_EXAMPLE=OFF -DJSONCPP_WITH_PKGCONFIG_SUPPORT=OFF
  # CMake before 4.2 looks for Apple's install_name_tool when cross compiling for macOS, it is never used (as in qt.mk of core)
  $(package)_config_opts_darwin += -DCMAKE_INSTALL_NAME_TOOL=true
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
