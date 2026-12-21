# SPDX-License-Identifier: GPL-2.0-only
include $(TOPDIR)/rules.mk

PKG_NAME:=mx5300-status
PKG_VERSION:=7
PKG_RELEASE:=1
PKG_LICENSE:=GPL-2.0-only

include $(INCLUDE_DIR)/package.mk

define Package/mx5300-status
  SECTION:=luci
  CATEGORY:=LuCI
  TITLE:=Linksys MX5300 PPE and NSS status
  DEPENDS:=@TARGET_qualcommax_ipq807x +rpcd +luci-base +nftables +kmod-nf-conntrack-netlink
endef

define Build/Prepare
	$(INSTALL_DIR) $(PKG_BUILD_DIR)
	$(CP) ./src/. $(PKG_BUILD_DIR)/
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CPPFLAGS) $(TARGET_CFLAGS) -Wall -Wextra -Werror \
		-o $(PKG_BUILD_DIR)/mx5300 $(PKG_BUILD_DIR)/mx5300.c $(TARGET_LDFLAGS)
endef

define Package/mx5300-status/install
	$(INSTALL_DIR) $(1)/usr/libexec/rpcd
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/mx5300 $(1)/usr/libexec/rpcd/mx5300
	$(CP) ./files/. $(1)/
endef

$(eval $(call BuildPackage,mx5300-status))
