package=openssl
$(package)_version=3.5.9
$(package)_download_path=https://github.com/openssl/openssl/releases/download/openssl-$($(package)_version)
$(package)_file_name=$(package)-$($(package)_version).tar.gz
$(package)_sha256_hash=603f5602e2eef00d77fbd429d34dcd5822bb301757a1bc9cdb24c670f1eb859a

# TLS of the stratum client only: static libraries, no programs, no assembler (the few TLS
# records of a stratum connection need no speed, and cross assemblers stay out of the build)
define $(package)_set_vars
  $(package)_config_env=AR="$($(package)_ar)" RANLIB="$($(package)_ranlib)" CC="$($(package)_cc)"
  $(package)_config_opts=--prefix=$(host_prefix) --libdir=lib
  $(package)_config_opts+=no-shared no-module no-dso no-engine no-asm no-apps no-tests no-docs no-quic
  $(package)_config_opts+=no-comp no-zlib no-ui-console
  $(package)_config_opts+=$($(package)_cflags) $($(package)_cppflags)
  # where the system keeps its certificates, read by SSL_CERT_FILE / SSL_CERT_DIR defaults
  $(package)_config_opts_linux+=--openssldir=/etc/ssl
  $(package)_config_opts_x86_64_linux+=linux-x86_64
  $(package)_config_opts_aarch64_linux+=linux-aarch64
  $(package)_config_opts_x86_64_mingw32+=mingw64
  $(package)_config_opts_aarch64_darwin+=darwin64-arm64
endef

define $(package)_config_cmds
  ./Configure $($(package)_config_opts)
endef

define $(package)_build_cmds
  $(MAKE) build_libs
endef

define $(package)_stage_cmds
  $(MAKE) DESTDIR=$($(package)_staging_dir) install_dev
endef

define $(package)_postprocess_cmds
  rm -rf share
endef
