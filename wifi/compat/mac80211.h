/* Wi-Fi: frames and elements as IEEE 802.11 writes them, and what the driver and the layer above it (mac.c of ours) tell each other. */
#pragma once
#define IEEE80211_FCTL_FTYPE 0x000c
#define IEEE80211_FCTL_STYPE 0x00f0
#define IEEE80211_FCTL_TODS 0x0100
#define IEEE80211_FCTL_FROMDS 0x0200
#define IEEE80211_FCTL_RETRY 0x0800
#define IEEE80211_FCTL_PM 0x1000
#define IEEE80211_FCTL_PROTECTED 0x4000
#define IEEE80211_FCTL_ORDER 0x8000
#define IEEE80211_SCTL_FRAG 0x000f
#define IEEE80211_SCTL_SEQ 0xfff0
#define IEEE80211_FTYPE_MGMT 0
#define IEEE80211_FTYPE_CTL 4
#define IEEE80211_FTYPE_DATA 8
#define IEEE80211_STYPE_ASSOC_REQ 0
#define IEEE80211_STYPE_ASSOC_RESP 0x10
#define IEEE80211_STYPE_PROBE_REQ 0x40
#define IEEE80211_STYPE_PROBE_RESP 0x50
#define IEEE80211_STYPE_BEACON 0x80
#define IEEE80211_STYPE_DISASSOC 0xa0
#define IEEE80211_STYPE_AUTH 0xb0
#define IEEE80211_STYPE_DEAUTH 0xc0
#define IEEE80211_STYPE_ACTION 0xd0
#define IEEE80211_STYPE_TRIGGER 0x20
#define IEEE80211_STYPE_PSPOLL 0xa0
#define IEEE80211_STYPE_NULLFUNC 0x40
#define IEEE80211_STYPE_QOS_DATA 0x80
#define IEEE80211_STYPE_QOS_NULLFUNC 0xc0
#define IEEE80211_QOS_CTL_LEN 2
#define IEEE80211_QOS_CTL_TAG1D_MASK 7
#define IEEE80211_QOS_CTL_TID_MASK 15
#define IEEE80211_QOS_CTL_EOSP 0x10
#define IEEE80211_HT_CTL_LEN 4
#define IEEE80211_MAX_SSID_LEN 32
#define IEEE80211_NUM_ACS 4
#define IEEE80211_NUM_TIDS 16
enum ieee80211_ac_numbers { IEEE80211_AC_VO, IEEE80211_AC_VI, IEEE80211_AC_BE, IEEE80211_AC_BK };
struct ieee80211_hdr { __le16 frame_control, duration_id; struct_group(addrs, u8 addr1[6]; u8 addr2[6]; u8 addr3[6];); __le16 seq_ctrl; u8 addr4[6]; } __packed __aligned(2); struct ieee80211_hdr_3addr { __le16 frame_control, duration_id; u8 addr1[6], addr2[6], addr3[6]; __le16 seq_ctrl; } __packed __aligned(2); struct ieee80211_qos_hdr { __le16 frame_control, duration_id; u8 addr1[6], addr2[6], addr3[6]; __le16 seq_ctrl, qos_ctrl; } __packed __aligned(2);
struct ieee80211_trigger { __le16 frame_control, duration; u8 ra[6], ta[6]; __le64 common_info; u8 variable[]; } __packed __aligned(2); struct ieee80211_tim_ie { u8 dtim_count, dtim_period, bitmap_ctrl, virtual_map[1]; } __packed;
struct ieee80211_mgmt { __le16 frame_control, duration; u8 da[6], sa[6], bssid[6]; __le16 seq_ctrl; union { struct { __le16 auth_alg, auth_transaction, status_code; u8 variable[]; } __packed auth; struct { __le16 reason_code; } __packed deauth; struct { __le16 capab_info, listen_interval; u8 variable[]; } __packed assoc_req; struct { __le16 capab_info, status_code, aid; u8 variable[]; } __packed assoc_resp; struct { __le64 timestamp; __le16 beacon_int, capab_info; u8 variable[]; } __packed beacon; struct { __le64 timestamp; __le16 beacon_int, capab_info; u8 variable[]; } __packed probe_resp; struct { u8 category; union { struct { u8 action, trans_id[2]; } __packed sa_query; } u; } __packed action; } u; } __packed __aligned(2);
struct element { u8 id, datalen, data[]; } __packed;
#define FC_(n, t, s) static inline bool ieee80211_is_##n(__le16 f) { return (f & 0xfc) == ((t) | (s)); }
FC_(beacon, 0, 0x80) FC_(probe_resp, 0, 0x50) FC_(probe_req, 0, 0x40) FC_(assoc_req, 0, 0) FC_(assoc_resp, 0, 0x10) FC_(auth, 0, 0xb0) FC_(deauth, 0, 0xc0) FC_(disassoc, 0, 0xa0) FC_(action, 0, 0xd0) FC_(trigger, 4, 0x20) FC_(pspoll, 4, 0xa0) FC_(nullfunc, 8, 0x40) FC_(qos_nullfunc, 8, 0xc0) FC_(back_req, 4, 0x80)
static inline bool ieee80211_is_mgmt(__le16 f) { return !(f & 12); } static inline bool ieee80211_is_ctl(__le16 f) { return (f & 12) == 4; } static inline bool ieee80211_is_data(__le16 f) { return (f & 12) == 8; } static inline bool ieee80211_is_data_qos(__le16 f) { return (f & 0x8c) == 0x88; } static inline bool ieee80211_is_any_nullfunc(__le16 f) { return ieee80211_is_nullfunc(f) || ieee80211_is_qos_nullfunc(f); } static inline bool ieee80211_has_a4(__le16 f) { return (f & 0x300) == 0x300; } static inline bool ieee80211_has_tods(__le16 f) { return f & 0x100; } static inline bool ieee80211_has_fromds(__le16 f) { return f & 0x200; } static inline bool ieee80211_has_protected(__le16 f) { return f & 0x4000; } static inline bool ieee80211_has_order(__le16 f) { return f & 0x8000; } static inline bool ieee80211_has_morefrags(__le16 f) { return f & 0x400; }
static inline unsigned ieee80211_hdrlen(__le16 f) { if (ieee80211_is_data(f)) { unsigned n = 24; if (ieee80211_has_a4(f)) n = 30; if (ieee80211_is_data_qos(f)) { n += 2; if (ieee80211_has_order(f)) n += 4; } return n; } if (ieee80211_is_mgmt(f)) return ieee80211_has_order(f) ? 28 : 24; return (f & 0xe0) == 0xc0 ? 10 : 16; }
static inline u8 *ieee80211_get_qos_ctl(const struct ieee80211_hdr *h) { return (u8 *)h + (ieee80211_has_a4(h->frame_control) ? 30 : 24); } static inline u8 ieee80211_get_tid(const struct ieee80211_hdr *h) { return *ieee80211_get_qos_ctl(h) & 15; } static inline u8 *ieee80211_get_DA(struct ieee80211_hdr *h) { return ieee80211_has_tods(h->frame_control) ? h->addr3 : h->addr1; }
static inline int ieee80211_get_hdrlen_from_skb(const struct sk_buff *s) { return (int)ieee80211_hdrlen(((const struct ieee80211_hdr *)s->data)->frame_control); }
#define WLAN_EID_SSID 0
#define WLAN_EID_VENDOR_SPECIFIC 221
#define WLAN_EID_EXT_CAPABILITY 127
#define WLAN_EID_COUNTRY 7
#define WLAN_OUI_WFA 0x506f9a
#define WLAN_OUI_TYPE_WFA_P2P 9
#define WLAN_CATEGORY_SA_QUERY 8
#define WLAN_ACTION_SA_QUERY_RESPONSE 1
#define WLAN_EXT_CAPA10_OBSS_NARROW_BW_RU_TOLERANCE_SUPPORT 0x80
#define SUITE(n) (0x000fac00u | (n))
#define WLAN_CIPHER_SUITE_WEP40 SUITE(1)
#define WLAN_CIPHER_SUITE_TKIP SUITE(2)
#define WLAN_CIPHER_SUITE_CCMP SUITE(4)
#define WLAN_CIPHER_SUITE_WEP104 SUITE(5)
#define WLAN_CIPHER_SUITE_AES_CMAC SUITE(6)
#define WLAN_CIPHER_SUITE_GCMP SUITE(8)
#define WLAN_CIPHER_SUITE_GCMP_256 SUITE(9)
#define WLAN_CIPHER_SUITE_CCMP_256 SUITE(10)
enum ieee80211_key_len { WLAN_KEY_LEN_WEP40 = 5, WLAN_KEY_LEN_WEP104 = 13, WLAN_KEY_LEN_CCMP = 16, WLAN_KEY_LEN_TKIP = 32, WLAN_KEY_LEN_AES_CMAC = 16, WLAN_KEY_LEN_GCMP = 16, WLAN_KEY_LEN_GCMP_256 = 32, WLAN_KEY_LEN_CCMP_256 = 32 };
/* channels */
enum nl80211_band { NL80211_BAND_2GHZ, NL80211_BAND_5GHZ, NL80211_BAND_60GHZ, NL80211_BAND_6GHZ, NUM_NL80211_BANDS }; enum nl80211_chan_width { NL80211_CHAN_WIDTH_20_NOHT, NL80211_CHAN_WIDTH_20, NL80211_CHAN_WIDTH_40, NL80211_CHAN_WIDTH_80, NL80211_CHAN_WIDTH_80P80, NL80211_CHAN_WIDTH_160, NL80211_CHAN_WIDTH_320 = 13 }; enum nl80211_channel_type { NL80211_CHAN_NO_HT, NL80211_CHAN_HT20 };
#define IEEE80211_CHAN_DISABLED 1
#define IEEE80211_CHAN_NO_IR 2
#define IEEE80211_CHAN_RADAR 8
#define IEEE80211_CHAN_NO_HT40PLUS 0x10
#define IEEE80211_CHAN_NO_HT40MINUS 0x20
#define IEEE80211_CHAN_PSD BIT(20)
struct ieee80211_channel { enum nl80211_band band; u32 center_freq; u16 freq_offset, hw_value; u32 flags; int max_antenna_gain, max_power, max_reg_power; u32 orig_flags; };
struct cfg80211_chan_def { struct ieee80211_channel *chan; enum nl80211_chan_width width; u32 center_freq1, center_freq2; u16 punctured; }; struct ieee80211_rate { u32 flags; u16 bitrate, hw_value, hw_value_short; };
static inline int ieee80211_channel_to_frequency(int c, enum nl80211_band b) { if (b == NL80211_BAND_2GHZ) return c == 14 ? 2484 : 2407 + c * 5; if (b == NL80211_BAND_6GHZ) return c == 2 ? 5935 : 5950 + c * 5; return 5000 + c * 5; } static inline int ieee80211_frequency_to_channel(int f) { return f == 2484 ? 14 : f < 2484 ? (f - 2407) / 5 : f < 5950 ? (f - 5000) / 5 : (f - 5950) / 5; }
static inline void cfg80211_chandef_create(struct cfg80211_chan_def *d, struct ieee80211_channel *c, enum nl80211_channel_type t) { memset(d, 0, sizeof *d); d->chan = c; d->center_freq1 = c->center_freq; d->width = t == NL80211_CHAN_NO_HT ? NL80211_CHAN_WIDTH_20_NOHT : NL80211_CHAN_WIDTH_20; } static inline bool cfg80211_channel_is_psc(struct ieee80211_channel *c) { return c->band == NL80211_BAND_6GHZ && ieee80211_frequency_to_channel((int)c->center_freq) % 16 == 5; }
/* capabilities */
struct ieee80211_mcs_info { u8 rx_mask[10]; __le16 rx_highest; u8 tx_params, reserved[3]; } __packed; struct ieee80211_sta_ht_cap { u16 cap; bool ht_supported; u8 ampdu_factor, ampdu_density; struct ieee80211_mcs_info mcs; }; struct ieee80211_vht_mcs_info { __le16 rx_mcs_map, rx_highest, tx_mcs_map, tx_highest; } __packed; struct ieee80211_sta_vht_cap { bool vht_supported; u32 cap; struct ieee80211_vht_mcs_info vht_mcs; };
struct ieee80211_he_cap_elem { u8 mac_cap_info[6], phy_cap_info[11]; } __packed; struct ieee80211_he_mcs_nss_supp { __le16 rx_mcs_80, tx_mcs_80, rx_mcs_160, tx_mcs_160, rx_mcs_80p80, tx_mcs_80p80; } __packed; struct ieee80211_sta_he_cap { bool has_he; struct ieee80211_he_cap_elem he_cap_elem; struct ieee80211_he_mcs_nss_supp he_mcs_nss_supp; u8 ppe_thres[25]; }; struct ieee80211_he_6ghz_capa { __le16 capa; };
struct ieee80211_eht_cap_elem_fixed { u8 mac_cap_info[2], phy_cap_info[9]; } __packed; struct ieee80211_eht_mcs_nss_supp_20mhz_only { union { struct { u8 rx_tx_mcs7_max_nss, rx_tx_mcs9_max_nss, rx_tx_mcs11_max_nss, rx_tx_mcs13_max_nss; }; u8 rx_tx_max_nss[4]; }; }; struct ieee80211_eht_mcs_nss_supp_bw { union { struct { u8 rx_tx_mcs9_max_nss, rx_tx_mcs11_max_nss, rx_tx_mcs13_max_nss; }; u8 rx_tx_max_nss[3]; }; }; struct ieee80211_eht_mcs_nss_supp { union { struct ieee80211_eht_mcs_nss_supp_20mhz_only only_20mhz; struct { struct ieee80211_eht_mcs_nss_supp_bw _80, _160, _320; } bw; }; }; struct ieee80211_sta_eht_cap { bool has_eht; struct ieee80211_eht_cap_elem_fixed eht_cap_elem; struct ieee80211_eht_mcs_nss_supp eht_mcs_nss_supp; u8 eht_ppe_thres[32]; };
struct ieee80211_sband_iftype_data { u16 types_mask; struct ieee80211_sta_he_cap he_cap; struct ieee80211_he_6ghz_capa he_6ghz_capa; struct ieee80211_sta_eht_cap eht_cap; };
struct ieee80211_supported_band { struct ieee80211_channel *channels; struct ieee80211_rate *bitrates; enum nl80211_band band; int n_channels, n_bitrates; struct ieee80211_sta_ht_cap ht_cap; struct ieee80211_sta_vht_cap vht_cap; u16 n_iftype_data; const struct ieee80211_sband_iftype_data *iftype_data; };
#define _ieee80211_set_sband_iftype_data(s, d, n) ((s)->iftype_data = (d), (s)->n_iftype_data = (u16)(n))
#define IEEE80211_HT_CAP_LDPC_CODING 0x0001
#define IEEE80211_HT_CAP_SUP_WIDTH_20_40 0x0002
#define IEEE80211_HT_CAP_SGI_20 0x0020
#define IEEE80211_HT_CAP_SGI_40 0x0040
#define IEEE80211_HT_CAP_TX_STBC 0x0080
#define IEEE80211_HT_CAP_RX_STBC 0x0300
#define IEEE80211_HT_CAP_RX_STBC_SHIFT 8
#define IEEE80211_HT_CAP_MAX_AMSDU 0x0800
#define IEEE80211_HT_CAP_DSSSCCK40 0x1000
#define IEEE80211_HT_MCS_TX_DEFINED 1
#define IEEE80211_HT_MAX_AMPDU_64K 3
#define IEEE80211_HT_MAX_AMPDU_FACTOR 13
#define IEEE80211_HT_MPDU_DENSITY_NONE 0
#define IEEE80211_VHT_CAP_MAX_MPDU_LENGTH_11454 2
#define IEEE80211_VHT_CAP_SUPP_CHAN_WIDTH_160MHZ 4
#define IEEE80211_VHT_CAP_RXLDPC 0x10
#define IEEE80211_VHT_CAP_SHORT_GI_80 0x20
#define IEEE80211_VHT_CAP_SHORT_GI_160 0x40
#define IEEE80211_VHT_CAP_TXSTBC 0x80
#define IEEE80211_VHT_CAP_RXSTBC_1 0x100
#define IEEE80211_VHT_CAP_RXSTBC_MASK 0x700
#define IEEE80211_VHT_CAP_SU_BEAMFORMER_CAPABLE 0x800
#define IEEE80211_VHT_CAP_SU_BEAMFORMEE_CAPABLE 0x1000
#define IEEE80211_VHT_CAP_BEAMFORMEE_STS_SHIFT 13
#define IEEE80211_VHT_CAP_SOUNDING_DIMENSIONS_MASK 0x70000
#define IEEE80211_VHT_CAP_MU_BEAMFORMER_CAPABLE 0x80000
#define IEEE80211_VHT_CAP_MU_BEAMFORMEE_CAPABLE 0x100000
#define IEEE80211_VHT_CAP_HTC_VHT 0x400000
#define IEEE80211_VHT_CAP_MAX_A_MPDU_LENGTH_EXPONENT_MASK 0x3800000
#define IEEE80211_VHT_MAX_AMPDU_1024K 7
#define IEEE80211_VHT_EXT_NSS_BW_CAPABLE 0x2000
#define IEEE80211_VHT_MCS_SUPPORT_0_7 0
#define IEEE80211_VHT_MCS_SUPPORT_0_9 2
#define IEEE80211_VHT_MCS_NOT_SUPPORTED 3
#define IEEE80211_HE_MCS_SUPPORT_0_11 2
#define IEEE80211_HE_MCS_NOT_SUPPORTED 3
#define IEEE80211_HE_MAC_CAP0_HTC_HE 1
#define IEEE80211_HE_MAC_CAP1_TF_MAC_PAD_DUR_16US 8
#define IEEE80211_HE_MAC_CAP2_ALL_ACK 2
#define IEEE80211_HE_MAC_CAP2_BSR 8
#define IEEE80211_HE_MAC_CAP3_OMI_CONTROL 2
#define IEEE80211_HE_MAC_CAP3_MAX_AMPDU_LEN_EXP_EXT_2 0x10
#define IEEE80211_HE_MAC_CAP4_OPS 0x20
#define IEEE80211_HE_MAC_CAP4_AMSDU_IN_AMPDU 0x40
#define IEEE80211_HE_MAC_CAP5_HT_VHT_TRIG_FRAME_RX 0x80
#define IEEE80211_HE_PHY_CAP0_CHANNEL_WIDTH_SET_40MHZ_IN_2G 2
#define IEEE80211_HE_PHY_CAP0_CHANNEL_WIDTH_SET_40MHZ_80MHZ_IN_5G 4
#define IEEE80211_HE_PHY_CAP0_CHANNEL_WIDTH_SET_160MHZ_IN_5G 8
#define IEEE80211_HE_PHY_CAP0_CHANNEL_WIDTH_SET_80PLUS80_MHZ_IN_5G 0x10
#define IEEE80211_HE_PHY_CAP0_CHANNEL_WIDTH_SET_MASK_ALL 0xfe
#define IEEE80211_HE_PHY_CAP1_DEVICE_CLASS_A 0x10
#define IEEE80211_HE_PHY_CAP1_LDPC_CODING_IN_PAYLOAD 0x20
#define IEEE80211_HE_PHY_CAP1_HE_LTF_AND_GI_FOR_HE_PPDUS_0_8US 0x40
#define IEEE80211_HE_PHY_CAP2_NDP_4x_LTF_AND_3_2US 2
#define IEEE80211_HE_PHY_CAP2_STBC_TX_UNDER_80MHZ 4
#define IEEE80211_HE_PHY_CAP2_STBC_RX_UNDER_80MHZ 8
#define IEEE80211_HE_PHY_CAP2_DOPPLER_TX 0x10
#define IEEE80211_HE_PHY_CAP3_DCM_MAX_CONST_TX_16_QAM 3
#define IEEE80211_HE_PHY_CAP3_DCM_MAX_TX_NSS_2 4
#define IEEE80211_HE_PHY_CAP3_DCM_MAX_CONST_RX_16_QAM 0x18
#define IEEE80211_HE_PHY_CAP3_RX_PARTIAL_BW_SU_IN_20MHZ_MU 0x40
#define IEEE80211_HE_PHY_CAP3_SU_BEAMFORMER 0x80
#define IEEE80211_HE_PHY_CAP4_SU_BEAMFORMEE 1
#define IEEE80211_HE_PHY_CAP4_MU_BEAMFORMER 2
#define IEEE80211_HE_PHY_CAP4_BEAMFORMEE_MAX_STS_UNDER_80MHZ_4 0x0c
#define IEEE80211_HE_PHY_CAP4_BEAMFORMEE_MAX_STS_ABOVE_80MHZ_4 0x60
#define IEEE80211_HE_PHY_CAP5_BEAMFORMEE_NUM_SND_DIM_UNDER_80MHZ_MASK 7
#define IEEE80211_HE_PHY_CAP5_NG16_SU_FEEDBACK 0x40
#define IEEE80211_HE_PHY_CAP5_NG16_MU_FEEDBACK 0x80
#define IEEE80211_HE_PHY_CAP6_CODEBOOK_SIZE_42_SU 1
#define IEEE80211_HE_PHY_CAP6_CODEBOOK_SIZE_75_MU 2
#define IEEE80211_HE_PHY_CAP6_TRIG_SU_BEAMFORMING_FB 4
#define IEEE80211_HE_PHY_CAP6_PARTIAL_BW_EXT_RANGE 0x20
#define IEEE80211_HE_PHY_CAP6_PPE_THRESHOLD_PRESENT 0x80
#define IEEE80211_HE_PHY_CAP7_POWER_BOOST_FACTOR_SUPP 2
#define IEEE80211_HE_PHY_CAP7_HE_SU_MU_PPDU_4XLTF_AND_08_US_GI 4
#define IEEE80211_HE_PHY_CAP7_MAX_NC_1 8
#define IEEE80211_HE_PHY_CAP8_HE_ER_SU_PPDU_4XLTF_AND_08_US_GI 1
#define IEEE80211_HE_PHY_CAP8_20MHZ_IN_40MHZ_HE_PPDU_IN_2G 2
#define IEEE80211_HE_PHY_CAP8_20MHZ_IN_160MHZ_HE_PPDU 4
#define IEEE80211_HE_PHY_CAP8_80MHZ_IN_160MHZ_HE_PPDU 8
#define IEEE80211_HE_PHY_CAP8_HE_ER_SU_1XLTF_AND_08_US_GI 0x10
#define IEEE80211_HE_PHY_CAP8_DCM_MAX_RU_996 0x80
#define IEEE80211_HE_PHY_CAP9_LONGER_THAN_16_SIGB_OFDM_SYM 1
#define IEEE80211_HE_PHY_CAP9_TX_1024_QAM_LESS_THAN_242_TONE_RU 4
#define IEEE80211_HE_PHY_CAP9_RX_1024_QAM_LESS_THAN_242_TONE_RU 8
#define IEEE80211_HE_PHY_CAP9_RX_FULL_BW_SU_USING_MU_WITH_COMP_SIGB 0x10
#define IEEE80211_HE_PHY_CAP9_RX_FULL_BW_SU_USING_MU_WITH_NON_COMP_SIGB 0x20
#define IEEE80211_HE_PHY_CAP9_NOMIMAL_PKT_PADDING_MASK 0xc0
#define IEEE80211_HE_PHY_CAP9_NOMINAL_PKT_PADDING_MASK 0xc0
#define IEEE80211_HE_PHY_CAP9_NOMINAL_PKT_PADDING_16US 2
#define IEEE80211_HE_PHY_CAP9_NOMIMAL_PKT_PADDING_16US 0x80
#define IEEE80211_HE_6GHZ_CAP_MIN_MPDU_START 7
#define IEEE80211_HE_6GHZ_CAP_MAX_AMPDU_LEN_EXP 0x38
#define IEEE80211_HE_6GHZ_CAP_MAX_MPDU_LEN 0xc0
#define IEEE80211_HE_OPERATION_ER_SU_DISABLE 0x10000
#define IEEE80211_PPE_THRES_NSS_MASK 7
#define IEEE80211_PPE_THRES_RU_INDEX_BITMASK_MASK 0x78
#define IEEE80211_PPE_THRES_INFO_PPET_SIZE 3
#define IEEE80211_PPE_THRES_INFO_HEADER_SIZE 7
#define IEEE80211_TRIGGER_TYPE_MASK 0xf
#define IEEE80211_TRIGGER_TYPE_BASIC 0
#define IEEE80211_TRIGGER_TYPE_MU_BAR 2
#define IEEE80211_TRIGGER_ULBW_MASK 0xc0000
#define IEEE80211_TRIGGER_ULBW_160_80P80MHZ 3
#define IEEE80211_P2P_OPPPS_ENABLE_BIT 0x80
#define IEEE80211_P2P_OPPPS_CTWINDOW_MASK 0x7f
#define IEEE80211_P2P_ATTR_ABSENCE_NOTICE 12
#define IEEE80211_WMM_IE_STA_QOSINFO_SP_ALL 0
#define cfg80211_ssid_eq(a, b) 0
/* states and settings */
enum nl80211_iftype { NL80211_IFTYPE_UNSPECIFIED, NL80211_IFTYPE_ADHOC, NL80211_IFTYPE_STATION, NL80211_IFTYPE_AP, NL80211_IFTYPE_AP_VLAN, NL80211_IFTYPE_WDS, NL80211_IFTYPE_MONITOR, NL80211_IFTYPE_MESH_POINT, NL80211_IFTYPE_P2P_CLIENT, NL80211_IFTYPE_P2P_GO, NL80211_IFTYPE_P2P_DEVICE, NL80211_IFTYPE_OCB, NL80211_IFTYPE_NAN, NUM_NL80211_IFTYPES };
enum rate_info_flags { RATE_INFO_FLAGS_MCS = 1, RATE_INFO_FLAGS_VHT_MCS = 2, RATE_INFO_FLAGS_SHORT_GI = 4, RATE_INFO_FLAGS_HE_MCS = 16, RATE_INFO_FLAGS_EHT_MCS = 128 }; enum rate_info_bw { RATE_INFO_BW_20, RATE_INFO_BW_5, RATE_INFO_BW_10, RATE_INFO_BW_40, RATE_INFO_BW_80, RATE_INFO_BW_160, RATE_INFO_BW_HE_RU, RATE_INFO_BW_320, RATE_INFO_BW_EHT_RU };
struct rate_info { u16 flags, legacy; u8 mcs, nss, bw, he_gi, he_dcm, he_ru_alloc, eht_gi, eht_ru_alloc; };
enum { NL80211_RATE_INFO_HE_GI_0_8, NL80211_RATE_INFO_HE_GI_1_6, NL80211_RATE_INFO_HE_GI_3_2 }; enum { NL80211_RATE_INFO_EHT_GI_0_8, NL80211_RATE_INFO_EHT_GI_1_6, NL80211_RATE_INFO_EHT_GI_3_2 }; enum nl80211_he_ru_alloc { NL80211_RATE_INFO_HE_RU_ALLOC_26, NL80211_RATE_INFO_HE_RU_ALLOC_52, NL80211_RATE_INFO_HE_RU_ALLOC_106, NL80211_RATE_INFO_HE_RU_ALLOC_242, NL80211_RATE_INFO_HE_RU_ALLOC_484, NL80211_RATE_INFO_HE_RU_ALLOC_996, NL80211_RATE_INFO_HE_RU_ALLOC_2x996 };
static inline u32 cfg80211_calculate_bitrate(struct rate_info *r) { return r->legacy; }
enum ieee80211_sta_state { IEEE80211_STA_NOTEXIST, IEEE80211_STA_NONE, IEEE80211_STA_AUTH, IEEE80211_STA_ASSOC, IEEE80211_STA_AUTHORIZED }; enum ieee80211_sta_rx_bandwidth { IEEE80211_STA_RX_BW_20, IEEE80211_STA_RX_BW_40, IEEE80211_STA_RX_BW_80, IEEE80211_STA_RX_BW_160, IEEE80211_STA_RX_BW_320 };
struct ieee80211_vif; struct ieee80211_sta; struct ieee80211_hw; struct wiphy;
#define CONF_(n, b) BSS_CHANGED_##n = 1 << (b)
enum { CONF_(ASSOC, 0), CONF_(ERP_SLOT, 3), CONF_(BSSID, 7), CONF_(BEACON, 8), CONF_(CQM, 10), CONF_(ARP_FILTER, 12), CONF_(PS, 17), CONF_(P2P_PS, 19), CONF_(MU_GROUPS, 23), CONF_(HE_BSS_COLOR, 29), BSS_CHANGED_BASIC_RATES = 32, BSS_CHANGED_BEACON_INT = 64, BSS_CHANGED_QOS = 1 << 13 };
struct ieee80211_p2p_noa_desc { u8 count; __le32 duration, interval, start_time; } __packed; struct ieee80211_p2p_noa_attr { u8 index, oppps_ctwindow; struct ieee80211_p2p_noa_desc desc[4]; } __packed; struct ieee80211_mu_group_data { u8 membership[8], position[16]; }; struct cfg80211_he_bss_color { u8 color; bool enabled, partial; };
enum ieee80211_ap_reg_power { IEEE80211_REG_UNSET_AP, IEEE80211_REG_LPI_AP, IEEE80211_REG_SP_AP, IEEE80211_REG_VLP_AP };
struct ieee80211_bss_conf { const u8 *bssid; struct cfg80211_he_bss_color he_bss_color; u8 htc_trig_based_pkt_ext; bool uora_exists; u16 frame_time_rts_th; bool he_support, eht_support, assoc, ibss_joined; u16 aid; bool use_short_slot, use_short_preamble, enable_beacon; u8 dtim_period; u16 beacon_int, assoc_capability; u64 sync_tsf; u32 sync_device_ts, basic_rates; s32 cqm_rssi_thold; u32 cqm_rssi_hyst; struct cfg80211_chan_def chandef; struct ieee80211_mu_group_data mu_group; __be32 arp_addr_list[4]; int arp_addr_cnt; bool qos, idle, ps; u8 ssid[32]; size_t ssid_len; struct ieee80211_p2p_noa_attr p2p_noa_attr; bool nontransmitted; u8 transmitter_bssid[6], bssid_index, bssid_indicator; enum ieee80211_ap_reg_power power_type; struct { u32 params; } he_oper; u16 eht_puncturing; };
#define IEEE80211_VIF_BEACON_FILTER 1
#define IEEE80211_VIF_SUPPORTS_CQM_RSSI 2
struct ieee80211_txq { struct ieee80211_vif *vif; struct ieee80211_sta *sta; u8 tid, ac; struct sk_buff_head q; struct list_head sched; u8 drv_priv[] __aligned(8); };
struct ieee80211_vif { enum nl80211_iftype type; struct ieee80211_bss_conf bss_conf; u8 addr[6] __aligned(2); bool p2p; u8 cab_queue, hw_queue[4]; struct ieee80211_txq *txq; u32 driver_flags, offload_flags; bool probe_req_reg; u8 drv_priv[] __aligned(8); };
struct ieee80211_sta_rates { int x; }; struct ieee80211_sta { u32 supp_rates[NUM_NL80211_BANDS]; u8 addr[6]; u16 aid, max_rx_aggregation_subframes; struct ieee80211_sta_ht_cap ht_cap; struct ieee80211_sta_vht_cap vht_cap; struct ieee80211_sta_he_cap he_cap; struct ieee80211_he_6ghz_capa he_6ghz_capa; struct ieee80211_sta_eht_cap eht_cap; bool wme, tdls, mfp; u8 uapsd_queues, max_sp, rx_nss; enum ieee80211_sta_rx_bandwidth bandwidth; u8 max_amsdu_subframes; u16 max_amsdu_len, max_rc_amsdu_len; struct ieee80211_txq *txq[17]; struct ieee80211_vif *vif; u8 drv_priv[] __aligned(8); };
enum { IEEE80211_KEY_FLAG_GENERATE_IV = 2, IEEE80211_KEY_FLAG_GENERATE_MMIC = 4, IEEE80211_KEY_FLAG_PAIRWISE = 8, IEEE80211_KEY_FLAG_SW_MGMT_TX = 16 }; enum set_key_cmd { SET_KEY, DISABLE_KEY };
struct ieee80211_key_conf { atomic64_t tx_pn; u32 cipher; u8 icv_len, iv_len, hw_key_idx; s8 keyidx; u16 flags; u8 keylen, key[]; }; struct ieee80211_key_seq { union { struct { u8 pn[6]; } ccmp; }; };
enum { IEEE80211_CONF_MONITOR = 1, IEEE80211_CONF_PS = 2, IEEE80211_CONF_IDLE = 4, IEEE80211_CONF_OFFCHANNEL = 8 }; enum { IEEE80211_CONF_CHANGE_PS = 16, IEEE80211_CONF_CHANGE_POWER = 32, IEEE80211_CONF_CHANGE_CHANNEL = 64, IEEE80211_CONF_CHANGE_IDLE = 256, IEEE80211_CONF_CHANGE_MONITOR = 8 };
struct ieee80211_conf { u32 flags; int power_level; struct cfg80211_chan_def chandef; }; struct ieee80211_chanctx_conf { struct cfg80211_chan_def def, min_def; u8 rx_chains_static, rx_chains_dynamic; bool radar_enabled; u8 drv_priv[] __aligned(8); };
#define IEEE80211_CHANCTX_CHANGE_WIDTH 1
struct ieee80211_tx_queue_params { u16 txop, cw_min, cw_max; u8 aifs; bool acm, uapsd, mu_edca; struct ieee80211_he_mu_edca_param_ac_rec { u8 aifsn, ecw_min_max, mu_edca_timer; } __packed mu_edca_param_rec; };
#define FIF_ALLMULTI 2
#define FIF_FCSFAIL 4
#define FIF_BCN_PRBRESP_PROMISC 16
#define FIF_CONTROL 32
#define FIF_OTHER_BSS 64
#define FIF_PROBE_REQ 256
enum ieee80211_ampdu_mlme_action { IEEE80211_AMPDU_RX_START, IEEE80211_AMPDU_RX_STOP, IEEE80211_AMPDU_TX_START, IEEE80211_AMPDU_TX_STOP_CONT, IEEE80211_AMPDU_TX_STOP_FLUSH, IEEE80211_AMPDU_TX_STOP_FLUSH_CONT, IEEE80211_AMPDU_TX_OPERATIONAL }; struct ieee80211_ampdu_params { enum ieee80211_ampdu_mlme_action action; struct ieee80211_sta *sta; u16 tid, ssn, buf_size, timeout; bool amsdu; };
#define IEEE80211_AMPDU_TX_START_IMMEDIATE 1
enum ieee80211_reconfig_type { IEEE80211_RECONFIG_TYPE_RESTART, IEEE80211_RECONFIG_TYPE_SUSPEND }; enum ieee80211_roc_type { IEEE80211_ROC_TYPE_NORMAL, IEEE80211_ROC_TYPE_MGMT_TX }; enum { IEEE80211_RC_BW_CHANGED = 1, IEEE80211_RC_SMPS_CHANGED = 2, IEEE80211_RC_SUPP_RATES_CHANGED = 4, IEEE80211_RC_NSS_CHANGED = 8 };
#define IEEE80211_IFACE_ITER_NORMAL 0
struct cfg80211_ssid { u8 ssid[32], ssid_len; }; struct cfg80211_scan_6ghz_params { u32 short_ssid, channel_idx; u8 bssid[6]; bool unsolicited_probe, short_ssid_valid, psc_no_listen; }; struct cfg80211_scan_request { struct cfg80211_ssid *ssids; int n_ssids; u32 n_channels; const u8 *ie; size_t ie_len; u16 duration; bool duration_mandatory; u32 flags; u8 mac_addr[6], mac_addr_mask[6], bssid[6]; bool scan_6ghz; u32 n_6ghz_params; struct cfg80211_scan_6ghz_params *scan_6ghz_params; bool no_cck; struct ieee80211_channel **channels; };
struct ieee80211_scan_ies { const u8 *ies[NUM_NL80211_BANDS]; size_t len[NUM_NL80211_BANDS]; const u8 *common_ies; size_t common_ie_len; }; struct ieee80211_scan_request { struct ieee80211_scan_ies ies; struct cfg80211_scan_request *req_p; struct cfg80211_scan_request req; }; struct cfg80211_scan_info { u64 scan_start_tsf; bool aborted; };
#define NL80211_SCAN_FLAG_RANDOM_ADDR 8
#define NL80211_SCAN_FLAG_RANDOM_SN 0x800
struct station_info { u64 filled; struct rate_info txrate, rxrate; s8 signal; };
#define NL80211_STA_INFO_TX_BITRATE 8
struct cfg80211_bitrate_mask { struct { u32 legacy; u8 ht_mcs[10]; u16 vht_mcs[8], he_mcs[8]; u8 gi, he_gi, he_ltf; } control[NUM_NL80211_BANDS]; };
#define NL80211_TID_CONFIG_ENABLE 0
#define NL80211_TID_CONFIG_ATTR_AMPDU_CTRL 8
#define NL80211_TID_CONFIG_ATTR_AMSDU_CTRL 11
struct cfg80211_tid_cfg { bool config_override; u8 tids; u64 mask; u8 noack, retry_long, retry_short, ampdu, rtscts, amsdu; }; struct cfg80211_tid_config { const u8 *peer; u32 n_tid_conf; struct cfg80211_tid_cfg tid_conf[]; };
#define NL80211_SAR_TYPE_POWER 0
struct cfg80211_sar_sub_specs { s32 power; u32 freq_range_index; }; struct cfg80211_sar_specs { u32 type, num_sub_specs; struct cfg80211_sar_sub_specs sub_specs[]; }; struct cfg80211_sar_freq_ranges { u32 start_freq, end_freq; }; struct cfg80211_sar_capa { u32 type, num_freq_ranges; const struct cfg80211_sar_freq_ranges *freq_ranges; }; struct cfg80211_bss { int x; struct ieee80211_channel *channel; const void *ies; }; struct cfg80211_bss_ies { int len; u8 data[]; }; struct cfg80211_gtk_rekey_data { const u8 *kek, *kck, *replay_ctr; }; struct cfg80211_wowlan { int x; }; struct cfg80211_pkt_pattern { int x; }; struct wiphy_wowlan_support { u32 flags; int n_patterns, pattern_max_len, pattern_min_len, max_pkt_offset, max_nd_match_sets; };
enum nl80211_reg_initiator { NL80211_REGDOM_SET_BY_CORE, NL80211_REGDOM_SET_BY_USER, NL80211_REGDOM_SET_BY_DRIVER, NL80211_REGDOM_SET_BY_COUNTRY_IE }; struct regulatory_request { enum nl80211_reg_initiator initiator; char alpha2[3]; int dfs_region; }; struct ieee80211_regdomain { char alpha2[3]; };
#define REGULATORY_STRICT_REG 2
#define REGULATORY_COUNTRY_IE_IGNORE 8
#define NL80211_CQM_RSSI_THRESHOLD_EVENT_LOW 0
#define NL80211_CQM_RSSI_THRESHOLD_EVENT_HIGH 1
enum nl80211_cqm_rssi_threshold_event { x_cqm_ };
struct ieee80211_iface_limit { u16 max, types; }; struct ieee80211_iface_combination { const struct ieee80211_iface_limit *limits; u32 num_different_channels; u16 max_interfaces; u8 n_limits; bool beacon_int_infra_match; u8 radar_detect_widths, radar_detect_regions; u32 beacon_int_min_gcd; }; struct wiphy_iftype_ext_capab { enum nl80211_iftype iftype; const u8 *extended_capabilities, *extended_capabilities_mask; u8 extended_capabilities_len; };
enum { NL80211_EXT_FEATURE_CAN_REPLACE_PTK0, NL80211_EXT_FEATURE_SCAN_RANDOM_SN, NL80211_EXT_FEATURE_SET_SCAN_DWELL, NL80211_EXT_FEATURE_N }; enum { WIPHY_FLAG_SUPPORTS_TDLS = 1, WIPHY_FLAG_TDLS_EXTERNAL_SETUP = 2, WIPHY_FLAG_AP_UAPSD = 4, WIPHY_FLAG_SPLIT_SCAN_6GHZ = 8, WIPHY_FLAG_DISABLE_WEXT = 16, WIPHY_FLAG_HAS_REMAIN_ON_CHANNEL = 32 };
#define NL80211_FEATURE_SCAN_RANDOM_MAC_ADDR 1
struct ieee80211_radiotap_he { __le16 data1, data2, data3, data4, data5, data6; };
enum { IEEE80211_RADIOTAP_HE_DATA1_DATA_MCS_KNOWN = 0x20, IEEE80211_RADIOTAP_HE_DATA1_BW_RU_ALLOC_KNOWN = 0x4000, IEEE80211_RADIOTAP_HE_DATA2_GI_KNOWN = 2 };
struct wiphy { u32 rts_threshold; u8 perm_addr[6]; struct ieee80211_supported_band *bands[NUM_NL80211_BANDS]; u32 flags, regulatory_flags, features, ext; u16 interface_modes; u32 available_antennas_tx, available_antennas_rx; const struct ieee80211_regdomain *regd; void (*reg_notifier)(struct wiphy *, struct regulatory_request *); u8 max_scan_ssids, max_sched_scan_ssids; u16 max_scan_ie_len, max_remain_on_channel_duration; struct { u64 peer, vif; } tid_config_support; const struct ieee80211_iface_combination *iface_combinations; int n_iface_combinations; const struct cfg80211_sar_capa *sar_capa; const struct wiphy_wowlan_support *wowlan; const struct wiphy_iftype_ext_capab *iftype_ext_capab; unsigned num_iftype_ext_capab; char fw_version[32]; struct ieee80211_hw *hw; const u32 *cipher_suites; int n_cipher_suites; };
static inline void wiphy_ext_feature_set(struct wiphy *w, int f) { w->ext |= 1u << f; } static inline struct ieee80211_hw *wiphy_to_ieee80211_hw(struct wiphy *w) { return w->hw; }
enum ieee80211_hw_flags { IEEE80211_HW_SIGNAL_DBM, IEEE80211_HW_HAS_RATE_CONTROL, IEEE80211_HW_MFP_CAPABLE, IEEE80211_HW_REPORTS_TX_ACK_STATUS, IEEE80211_HW_AMPDU_AGGREGATION, IEEE80211_HW_RX_INCLUDES_FCS, IEEE80211_HW_TX_AMSDU, IEEE80211_HW_SUPPORT_FAST_XMIT, IEEE80211_HW_SUPPORTS_AMSDU_IN_AMPDU, IEEE80211_HW_SUPPORTS_PS, IEEE80211_HW_SUPPORTS_DYNAMIC_PS, IEEE80211_HW_SINGLE_SCAN_ON_ALL_BANDS, IEEE80211_HW_SUPPORTS_MULTI_BSSID, IEEE80211_HW_WANT_MONITOR_VIF, IEEE80211_HW_CONNECTION_MONITOR, IEEE80211_HW_SUPPORTS_VHT_EXT_NSS_BW, IEEE80211_HW_N };
struct ieee80211_hw { struct ieee80211_conf conf; struct wiphy *wiphy; const char *rate_control_algorithm; void *priv; unsigned long flags[1]; unsigned extra_tx_headroom, extra_beacon_tailroom; int vif_data_size, sta_data_size, chanctx_data_size, txq_data_size; u16 queues, max_listen_interval; s8 max_signal; u8 max_rates, max_report_rates, max_rate_tries; u16 max_rx_aggregation_subframes, max_tx_aggregation_subframes; u8 uapsd_queues, uapsd_max_sp_len, radiotap_mcs_details; u16 radiotap_vht_details; u8 max_nan_de_entries; };
#define ieee80211_hw_set(h, f) set_bit(IEEE80211_HW_##f, (h)->flags)
#define ieee80211_hw_check(h, f) test_bit(IEEE80211_HW_##f, (h)->flags)
#define SET_IEEE80211_DEV(h, d) ((void)(d))
#define SET_IEEE80211_PERM_ADDR(h, a) memcpy((h)->wiphy->perm_addr, a, 6)
/* what goes with a packet */
enum { IEEE80211_TX_CTL_REQ_TX_STATUS = BIT(0), IEEE80211_TX_CTL_NO_ACK = BIT(2), IEEE80211_TX_CTL_AMPDU = BIT(6), IEEE80211_TX_STAT_ACK = BIT(9), IEEE80211_TX_CTL_NO_CCK_RATE = BIT(13), IEEE80211_TX_CTL_SEND_AFTER_DTIM = BIT(4), IEEE80211_TX_CTL_TX_OFFCHAN = BIT(22), IEEE80211_TX_STAT_NOACK_TRANSMITTED = BIT(27), IEEE80211_TX_CTL_USE_MINRATE = BIT(29), IEEE80211_TX_CTL_DONTFRAG = BIT(30) }; enum { IEEE80211_TX_CTRL_PORT_CTRL_PROTO = 1 };
struct ieee80211_tx_rate { s8 idx; u16 count, flags; }; struct ieee80211_tx_info { u32 flags, band; u16 ack_frame_id; union { struct { struct ieee80211_vif *vif; struct ieee80211_key_conf *hw_key; u32 flags; bool use_cts_prot; } control; struct { s32 ack_signal; void *status_driver_data[4]; } status; void *driver_data[3]; }; };
#define IEEE80211_SKB_CB(s) ((struct ieee80211_tx_info *)(s)->cb)
#define IEEE80211_TX_STATUS_HEADROOM 0
enum mac80211_rx_flags { RX_FLAG_MMIC_ERROR = 1, RX_FLAG_DECRYPTED = 2, RX_FLAG_ONLY_MONITOR = 4, RX_FLAG_MMIC_STRIPPED = 8, RX_FLAG_IV_STRIPPED = 16, RX_FLAG_FAILED_FCS_CRC = 32, RX_FLAG_MACTIME_START = 128, RX_FLAG_NO_SIGNAL_VAL = 256, RX_FLAG_AMPDU_DETAILS = 512, RX_FLAG_AMPDU_LAST_KNOWN = 2048, RX_FLAG_ICV_STRIPPED = 1 << 21, RX_FLAG_RADIOTAP_HE = 1 << 24, RX_FLAG_RADIOTAP_TLV_AT_END = 1 << 25, RX_FLAG_MIC_STRIPPED = 1 << 26 }; enum { RX_ENC_FLAG_SHORTPRE = 1, RX_ENC_FLAG_SHORT_GI = 4, RX_ENC_FLAG_LDPC = 128, RX_ENC_FLAG_STBC_SHIFT = 5, RX_ENC_FLAG_STBC_MASK = 96 }; enum mac80211_rx_encoding { RX_ENC_LEGACY, RX_ENC_HT, RX_ENC_VHT, RX_ENC_HE, RX_ENC_EHT };
struct ieee80211_rx_status { u64 mactime, boottime_ns; u32 device_timestamp, ampdu_reference, flag; u16 freq, freq_offset; u8 enc_flags, encoding, bw, he_ru, he_gi, he_dcm, rate_idx, nss, rx_flags, band, antenna; s8 signal; u8 chains; s8 chain_signal[4]; u8 ampdu_delimiter_crc; };
#define IEEE80211_SKB_RXCB(s) ((struct ieee80211_rx_status *)(s)->cb)
struct ieee80211_tx_control { struct ieee80211_sta *sta; }; struct ieee80211_prep_tx_info { u16 duration; bool success; };
struct ieee80211_ops { void (*tx)(struct ieee80211_hw *, struct ieee80211_tx_control *, struct sk_buff *); void (*wake_tx_queue)(struct ieee80211_hw *, struct ieee80211_txq *); int (*start)(struct ieee80211_hw *); void (*stop)(struct ieee80211_hw *); int (*config)(struct ieee80211_hw *, u32); int (*add_interface)(struct ieee80211_hw *, struct ieee80211_vif *); int (*change_interface)(struct ieee80211_hw *, struct ieee80211_vif *, enum nl80211_iftype, bool); void (*remove_interface)(struct ieee80211_hw *, struct ieee80211_vif *); void (*configure_filter)(struct ieee80211_hw *, unsigned, unsigned *, u64); void (*bss_info_changed)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_bss_conf *, u32);
    int (*start_ap)(struct ieee80211_hw *, struct ieee80211_vif *); void (*stop_ap)(struct ieee80211_hw *, struct ieee80211_vif *); int (*set_tim)(struct ieee80211_hw *, struct ieee80211_sta *, bool); int (*conf_tx)(struct ieee80211_hw *, struct ieee80211_vif *, u16, const struct ieee80211_tx_queue_params *); int (*sta_state)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_sta *, enum ieee80211_sta_state, enum ieee80211_sta_state); int (*set_key)(struct ieee80211_hw *, enum set_key_cmd, struct ieee80211_vif *, struct ieee80211_sta *, struct ieee80211_key_conf *); int (*ampdu_action)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_ampdu_params *); int (*set_rts_threshold)(struct ieee80211_hw *, u32); void (*sta_statistics)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_sta *, struct station_info *); void (*flush)(struct ieee80211_hw *, struct ieee80211_vif *, u32, bool); int (*set_bitrate_mask)(struct ieee80211_hw *, struct ieee80211_vif *, const struct cfg80211_bitrate_mask *); int (*set_antenna)(struct ieee80211_hw *, u32, u32); int (*get_antenna)(struct ieee80211_hw *, u32 *, u32 *);
    void (*sw_scan_start)(struct ieee80211_hw *, struct ieee80211_vif *, const u8 *); void (*sw_scan_complete)(struct ieee80211_hw *, struct ieee80211_vif *); void (*reconfig_complete)(struct ieee80211_hw *, enum ieee80211_reconfig_type); int (*hw_scan)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_scan_request *); void (*cancel_hw_scan)(struct ieee80211_hw *, struct ieee80211_vif *); int (*add_chanctx)(struct ieee80211_hw *, struct ieee80211_chanctx_conf *); void (*remove_chanctx)(struct ieee80211_hw *, struct ieee80211_chanctx_conf *); void (*change_chanctx)(struct ieee80211_hw *, struct ieee80211_chanctx_conf *, u32); int (*assign_vif_chanctx)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_chanctx_conf *); void (*unassign_vif_chanctx)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_chanctx_conf *); int (*remain_on_channel)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_channel *, int, enum ieee80211_roc_type); int (*cancel_remain_on_channel)(struct ieee80211_hw *, struct ieee80211_vif *); int (*set_sar_specs)(struct ieee80211_hw *, const struct cfg80211_sar_specs *); void (*sta_rc_update)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_sta *, u32); int (*set_tid_config)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_sta *, struct cfg80211_tid_config *); };
#define ieee80211_tu_to_usec(t) (1024 * (t))
#define TU_TO_EXP_TIME(x) (jiffies + (x))
#define ieee80211_queue_work(h, w) schedule_work(w)
#define ieee80211_queue_delayed_work(h, w, d) schedule_delayed_work(w, d)
/* what the driver calls: ours is in mac.c */
struct ieee80211_hw *ieee80211_alloc_hw(size_t priv, const struct ieee80211_ops *ops); void ieee80211_free_hw(struct ieee80211_hw *h); int ieee80211_register_hw(struct ieee80211_hw *h); void ieee80211_unregister_hw(struct ieee80211_hw *h); void ieee80211_restart_hw(struct ieee80211_hw *h); void ieee80211_rx_napi(struct ieee80211_hw *h, struct ieee80211_sta *s, struct sk_buff *k, struct napi_struct *n); void ieee80211_tx_status_ni(struct ieee80211_hw *h, struct sk_buff *k); void ieee80211_free_txskb(struct ieee80211_hw *h, struct sk_buff *k); struct sk_buff *ieee80211_tx_dequeue(struct ieee80211_hw *h, struct ieee80211_txq *q); void ieee80211_scan_completed(struct ieee80211_hw *h, struct cfg80211_scan_info *i);
#define ieee80211_tx_status_irqsafe ieee80211_tx_status_ni
#define ieee80211_tx_dequeue_ni ieee80211_tx_dequeue
#define ieee80211_rx_irqsafe(h, s) ieee80211_rx_napi(h, NULL, s, NULL)
static inline void ieee80211_tx_info_clear_status(struct ieee80211_tx_info *i) { memset(&i->status, 0, sizeof i->status); }
static inline void ieee80211_stop_queues(struct ieee80211_hw *h) { (void)h; } static inline void ieee80211_wake_queues(struct ieee80211_hw *h) { (void)h; } void ieee80211_schedule_txq(struct ieee80211_hw *h, struct ieee80211_txq *q); struct ieee80211_txq *ieee80211_next_txq(struct ieee80211_hw *h, u8 ac); void ieee80211_return_txq(struct ieee80211_hw *h, struct ieee80211_txq *q, bool force); static inline void ieee80211_txq_schedule_start(struct ieee80211_hw *h, u8 ac) { (void)h; (void)ac; } static inline void ieee80211_txq_schedule_end(struct ieee80211_hw *h, u8 ac) { (void)h; (void)ac; } void ieee80211_txq_get_depth(struct ieee80211_txq *q, unsigned long *f, unsigned long *b);
void ieee80211_iterate_stations_atomic(struct ieee80211_hw *h, void (*f)(void *, struct ieee80211_sta *), void *d); void ieee80211_iterate_active_interfaces_atomic(struct ieee80211_hw *h, u32 fl, void (*f)(void *, u8 *, struct ieee80211_vif *), void *d); void ieee80211_iter_keys(struct ieee80211_hw *h, struct ieee80211_vif *v, void (*f)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_sta *, struct ieee80211_key_conf *, void *), void *d);
#define ieee80211_iter_keys_rcu ieee80211_iter_keys
struct ieee80211_sta *ieee80211_find_sta(struct ieee80211_vif *v, const u8 *a); struct sk_buff *ieee80211_nullfunc_get(struct ieee80211_hw *h, struct ieee80211_vif *v, ...); struct sk_buff *ieee80211_pspoll_get(struct ieee80211_hw *h, struct ieee80211_vif *v); struct sk_buff *ieee80211_proberesp_get(struct ieee80211_hw *h, struct ieee80211_vif *v); struct sk_buff *ieee80211_probereq_get(struct ieee80211_hw *h, const u8 *src, const u8 *ssid, size_t n, size_t tail); struct sk_buff *ieee80211_beacon_get_tim(struct ieee80211_hw *h, struct ieee80211_vif *v, u16 *o, u16 *l, ...);
int ieee80211_start_tx_ba_session(struct ieee80211_sta *s, u16 tid, u16 to); int ieee80211_stop_tx_ba_session(struct ieee80211_sta *s, u16 tid); static inline void ieee80211_stop_tx_ba_cb_irqsafe(struct ieee80211_vif *v, const u8 *r, u16 t) { (void)v; (void)r; (void)t; } static inline void ieee80211_start_tx_ba_cb_irqsafe(struct ieee80211_vif *v, const u8 *r, u16 t) { (void)v; (void)r; (void)t; }
void ieee80211_connection_loss(struct ieee80211_vif *v); static inline void ieee80211_cqm_rssi_notify(struct ieee80211_vif *v, int e, s32 l, gfp_t f) { (void)v; (void)e; (void)l; (void)f; } static inline void ieee80211_ready_on_channel(struct ieee80211_hw *h) { (void)h; } static inline void ieee80211_remain_on_channel_expired(struct ieee80211_hw *h) { (void)h; } 
const u8 *cfg80211_find_ie(u8 id, const u8 *p, int n); const struct element *cfg80211_find_elem(u8 id, const u8 *p, int n); static inline const u8 *cfg80211_find_vendor_ie(unsigned o, int t, const u8 *p, unsigned n) { (void)o; (void)t; (void)p; (void)n; return NULL; } static inline int cfg80211_get_p2p_attr(const u8 *p, unsigned n, int a, u8 *b, unsigned l) { (void)p; (void)n; (void)a; (void)b; (void)l; return -EINVAL; } static inline void cfg80211_bss_iter(struct wiphy *w, struct cfg80211_chan_def *d, void (*f)(struct wiphy *, struct cfg80211_bss *, void *), void *x) { (void)w; (void)d; (void)f; (void)x; }
static inline int regulatory_hint(struct wiphy *w, const char *a) { (void)w; (void)a; return 0; } static inline void wiphy_rfkill_set_hw_state(struct wiphy *w, bool b) { (void)w; (void)b; }
