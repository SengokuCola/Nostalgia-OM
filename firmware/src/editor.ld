/* Modified by SengokuCola for the Caduceus for OM-3 fork. */
cc_stock_recdisp = 0x60c05747;
fb_gui_message = 0x610fd345;
fb_gui_resume = 0x610fd061;
fb_mm_alloc = 0x60541c42;
fb_mm_address = 0x60542165;
fb_mm_free = 0x60541dda;
ia_target_resume = 0x601760c1;
ia_feedback_resume = 0x6016864c;
ia_bayer_set = 0x608ac9a2;
ia_ori_resume = 0x6055e494;
ir_prepare_resume = 0x60172462;
s2_wb_tap_resume = 0x60585a95;
s2_lens_ape_eq7 = 0x6017c099;
s2_lens_ape_resume = 0x6017c07f;
s2_lens_ape_ret = 0x6017c0ba;
s2_lens_ape_drycb = 0x6017c63b;
s2_lens_ape_post = 0x6017fd7d;
s2_lens_bus_resume = 0x607155f8;
s2_lens_bus_bypass = 0x60715601;
ir_async_submit = 0x6016d94e;
a8_native_one_shot = 0x6007662a;
a8_native_defer = 0x60072c53;
ir_closed_resume = 0x6054dd65;
irs_rename = 0x608d5025;
NOTIFY_MGR = 0x60bb4965;
NOTIFY_BEGIN = 0x60bb786d;
NOTIFY_END = 0x60bb788d;
SECTIONS {
  .hook_it_cbs 0x60b2aacd : { *(.hook_it_cbs) }
  .hook_it_pos 0x60168584 : { *(.hook_it_pos) }
  .hook_it_rx  0x60167a27 : { *(.hook_it_rx) }
  .hook_id_position_list 0x601679a9 : { *(.hook_id_position_list) }
  .hook_ic_submit 0x6016d94e : { *(.hook_ic_submit) }
  .hook_ic_reply  0x6016da71 : { *(.hook_ic_reply) }
  .hook_ia_target 0x601760bb : { *(.hook_ia_target) }
  .hook_s2_bayer 0x6055e5bc : { *(.hook_s2_bayer) }
  .hook_a53_sget 0x60419315 : { *(.hook_a53_sget) }
  .hook_a53_rv   0x60c04866 : { *(.hook_a53_rv) }
  .hook_s2_limit 0x60d0735a : { *(.hook_s2_limit) }
  .hook_s2_wb_tap 0x60585a8e : { *(.hook_s2_wb_tap) }
  .hook_s2_lens_ape 0x6017c079 : { *(.hook_s2_lens_ape) }
  .hook_s2_lens_bus 0x607155f2 : { *(.hook_s2_lens_bus) }
  .hook_ia_feedback 0x60168647 : { *(.hook_ia_feedback) }
  .hook_ia_bayer 0x608a94eb : { *(.hook_ia_bayer) }
  .hook_ia_ori 0x6055e48e : { *(.hook_ia_ori) }
  .hook_ir_prepare 0x6017245d : { *(.hook_ir_prepare) }
  .hook_ir_closed 0x6054dd60 : { *(.hook_ir_closed) }
  .fb_runtime 0x6031f000 : { *(.fb_runtime) }
  .hook_fb_clock 0x610fd05c : { *(.hook_fb_clock) }
  .hook_cc_recdisp 0x60cbfa42 : { *(.hook_cc_recdisp) }

  .hook_fb_touch 0x611998f1 : { *(.hook_fb_touch) }
  .hook_fb_key 0x610b9fdb : { *(.hook_fb_key) }
  .hook_sb_done 0x6054c30f : { *(.hook_sb_done) }
  .hook_sb_wav  0x6017bb1a : { *(.hook_sb_wav) }
  .hook_sb_vol  0x60449f2a : { *(.hook_sb_vol) }
  .hook_af_write 0x609a0e4f : { *(.hook_af_write) }
  .hook_zaf_lv 0x609ed0d4 : { *(.hook_zaf_lv) }
  .hook_zaf_eng 0x60902150 : { *(.hook_zaf_eng) }
  .hook_zaf_llk1 0x6098fcc4 : { *(.hook_zaf_llk1) }
  .hook_zaf_cap 0x6094e4df : { *(.hook_zaf_cap) }
  .hook_zaf_disp 0x6095013d : { *(.hook_zaf_disp) }
  .hook_zaf_lpos 0x609901b6 : { *(.hook_zaf_lpos) }
  .hook_zaf_lut 0x609525e3 : { *(.hook_zaf_lut) }
  .hook_dr_abs 0x60901b15 : { *(.hook_dr_abs) }
  .hook_dr_sync 0x60901b91 : { *(.hook_dr_sync) }
  .hook_dr_async 0x60901bc9 : { *(.hook_dr_async) }
  .hook_dr_main 0x60901bf2 : { *(.hook_dr_main) }
  .hook_dr_sub 0x60901c05 : { *(.hook_dr_sub) }
  .hook_dr_abs2 0x6092f70b : { *(.hook_dr_abs2) }
  .hook_dr_mft_move 0x609ae38b : { *(.hook_dr_mft_move) }
  .hook_dr_mft_move2 0x609ae396 : { *(.hook_dr_mft_move2) }
  .hook_dr_mft_ofs 0x609aeb13 : { *(.hook_dr_mft_ofs) }
  .hook_dr_mft_ofs2 0x609af02d : { *(.hook_dr_mft_ofs2) }
  .hook_fs_image 0x60210fd3 : { *(.hook_fs_image) }
  .hook_fs_level 0x60211067 : { *(.hook_fs_level) }
  .hook_fs_tick 0x601f15c4 : { *(.hook_fs_tick) }
  .hook_fs_stop 0x601f158a : { *(.hook_fs_stop) }
  .hook_fs_th   0x601f1d66 : { *(.hook_fs_th) }
  .hook_color   0x60518615 : { *(.hook_color) }
  .hook_crs     0x60061183 : { *(.hook_crs) }   /* crop modes: the settings store write (power-off: M patched in RAM) */
  .hook_crb     0x6006120e : { *(.hook_crb) }   /* crop modes: the buffer before the write (after a menu) */
  .hook_crg     0x611cb24d : { *(.hook_crg) }   /* crop round 3: the GUI screen spec's ratio byte */
  .hook_crh     0x60dc4bb1 : { *(.hook_crh) }   /* crop round 5: the live histogram's area (Set_Histogram_CalcMode) */
  .hook_crk     0x6111341e : { *(.hook_crk) }   /* crop round 9c: the single frame's info build, after its label code */
  .hook_crq     0x60c7c18a : { *(.hook_crq) }   /* crop round 10: the play component's record-mode lookup (reads only) */
  .hook_crr     0x611133cd : { *(.hook_crr) }   /* crop round 10: SimplePlayCommon's quality lookup */
  .hook_cz1     0x60c15483 : { *(.hook_cz1) }   /* #97: live view zoom, getZoomArea's ratio read (Magnify) */
  .hook_cz2     0x60c13f97 : { *(.hook_cz2) }   /* #97: the same read in adjustZoomFrameLimitPos */
  .hook_cz3     0x611f965a : { *(.hook_cz3) }   /* #97: the Image Aspect screen's size record lookup */
  .hook_shutter 0x60415216 : { *(.hook_shutter) }
  .ext1         0x6031e910 : { *(.ext1) }
  .ext4         0x60a8f088 : { *(.ext4) }
  .hook_set     0x60b8798b : { *(.hook_set) }
  .hook_pmod    0x6129ba07 : { *(.hook_pmod) }
  .hook_rsp     0x611c3cb5 : { *(.hook_rsp) }
  .hook_su      0x604b7730 : { *(.hook_su) }
  .hook_sel2    0x60504b5d : { *(.hook_sel2) }
  .hook_tch     0x612a8db3 : { *(.hook_tch) }     /* #75: a touch's idle re-arm, 30 s in Picture Mode */
  .hook_c1e     0x605053cc : { *(.hook_c1e) }
  .hook_wl      0x604b8d91 : { *(.hook_wl) }
  .hook_trs     0x604cf156 : { *(.hook_trs) }
  .hook_trl     0x604cf1a4 : { *(.hook_trl) }
  .hook_dp1     0x6054fffd : { *(.hook_dp1) }     /* #91: the per-photo Detail / Drive Priority choice (development parameters +323) */
  .hook_dp2     0x60558041 : { *(.hook_dp2) }     /* #91: the same choice for capture+7482 */
  .hook_tone    0x605197d7 : { *(.hook_tone) }
  .hook_fx      0x60555e50 : { *(.hook_fx) }
  .hook_lv      0x6046b8bb : { *(.hook_lv) }
  .hook_wt      0x605048c1 : { *(.hook_wt) }
  .hook_ag      0x610833b3 : { *(.hook_ag) }
  .hook_dl      0x610ba015 : { *(.hook_dl) }
  .hook_dmg     0x6109355f : { *(.hook_dmg) }
  .hook_ex      0x60457578 : { *(.hook_ex) }
  .hook_scw     0x61157d30 : { *(.hook_scw) }
  .hook_stw     0x6128b1d3 : { *(.hook_stw) }
  .hook_nr1     0x603c8038 : { *(.hook_nr1) }
  .hook_nr2     0x603e7891 : { *(.hook_nr2) }
  .hook_sh      0x603e767f : { *(.hook_sh) }
  .hook_cl      0x604955f1 : { *(.hook_cl) }
  .hook_rng     0x611d1041 : { *(.hook_rng) }
  .hook_dot     0x611d10fb : { *(.hook_dot) }
  .hook_lc      0x611d1982 : { *(.hook_lc) }
  .hook_str     0x610f56a6 : { *(.hook_str) }
  .hook_pg      0x611d07a4 : { *(.hook_pg) }
  .hook_pg2     0x611c3709 : { *(.hook_pg2) }
  .hook_arw     0x611d0be0 : { *(.hook_arw) }
  .hook_rev     0x611b21e8 : { *(.hook_rev) }
  .hook_stp     0x611b201b : { *(.hook_stp) }
  .hook_ic      0x610f5611 : { *(.hook_ic) }
  .hook_vsc_osd_adr 0x60211083 : { *(.hook_vsc_osd_adr) }
  .hook_vsc_dma     0x6020e7ff : { *(.hook_vsc_dma) }
  .hook_gx      0x610f6016 : { *(.hook_gx) }
  .hook_pme     0x6125becc : { *(.hook_pme) }
  .hook_sc      0x610cdf05 : { *(.hook_sc) }
  .hook_pu      0x611d04ec : { *(.hook_pu) }
  .hook_pe      0x611d059c : { *(.hook_pe) }   /* the Picture Mode update's end: the bottom bar back off the grid rows */
  .hook_rr      0x611356e6 : { *(.hook_rr) }   /* the row refresh (property 275's handler): the holder's scene swap */
  .hook_inf     0x611c29c2 : { *(.hook_inf) }   /* rgb-curves: INFO goes to the row's panel for 5397 / 5398 / RG_IT */
  .hook_rsi     0x611c296f : { *(.hook_rsi) }   /* rgb-curves: the held-OK reset the same */
  .hook_mx      0x6051485a : { *(.hook_mx) }    /* colour mix: the matrix function's row-scaling call */
  .hook_bar     0x611d1035 : { *(.hook_bar) }
  .hook_rda     0x611d16b4 : { *(.hook_rda) }
  .hook_rdb     0x611d1725 : { *(.hook_rdb) }
  .hook_si      0x6123043d : { *(.hook_si) }
  .hook_bga     0x6123825e : { *(.hook_bga) }   /* border preview: the grid builders' grid read -> bl_gv */
  .hook_bgb     0x611cb433 : { *(.hook_bgb) }
  .hook_bgc     0x611e44d7 : { *(.hook_bgc) }
  .hook_bgd     0x611eae1e : { *(.hook_bgd) }
  .hook_blk     0x611c7922 : { *(.hook_blk) }   /* border preview: the line lookup's loop end -> bl_tail */
  .hook_fv      0x6120b698 : { *(.hook_fv) }    /* fwver: the Firmware Version page's build, its end -> fv_add */
  .ext2         0x607187a8 : { *(.ext2) }
  .ext7         0x6164afd0 : { *(.ext7) }
  .ext3         0x6081fe10 : { *(.ext3) }
  .ext8         0x617e45f0 : { *(.ext8) }
  .ext5         0x60adb5b0 : { *(.ext5) }
  .ext10        0x61aa4300 : { *(.ext10) }
  .ext6         0x60f49590 : { *(.ext6) }
  .ext9         0x619a9670 : { *(.ext9) }
  .ext11        0x60f49800 : { *(.ext11) }
  .ext12        0x60f59800 : { *(.ext12) }
  .ext13        0x60fac000 : { *(.ext13) }   /* v0.30 test 10: the debug log, after the RGB work area */
}
color_builder = 0x60518381;
it_cbs_back   = 0x60b2aad3;
it_pos_write  = 0x60156566;
it_rx_back    = 0x60167a2d;
it_diag_stock_store = 0x601679af;
it_diag_store_count = 0x601679db;
a7_native_read = 0x6016d303;
ic_submit_back = 0x6016d953;
ic_reply_call = 0x6016da76;
ic_reply_exit = 0x6016da7c;
si_get44      = 0x610fd8ef;   /* screen info: the shooting-screen updater's settings getter (d0 id, a0 out) */
si_sv0        = 0x60b8781f;   /* screen info: the facade's stock SetValue (vtable +4) */
si_back       = 0x61230443;   /* screen info: after the hook's replaced mov 0x62ceeb54,a0 */
pm_back       = 0x611bd90f;
stock_sel     = 0x60b86a01;
rng_back      = 0x611d1090;
dot_back      = 0x611d1103;
lc_back       = 0x611d19b4;
cha_back      = 0x611c2446;
chb_back      = 0x611c25a1;
chc_back      = 0x611c2705;
chd_back      = 0x611c2867;
chf_back      = 0x611c2d03;
lch_back      = 0x611d0b72;
HS_CASE       = 0x611d04e5;   /* rgb-curves: the column update's case for H&S (5398) */
LC_PICK       = 0x611c7785;   /* rgb-curves: the left cell's pick from an option list (lch_back's call) */
LC_DONE       = 0x611d0b90;
STAR_END      = 0x611d1acb;
INF_GO        = 0x611c29cf;   /* rgb-curves: the row event function (0x611c28xx): INFO to the row's panel */
INF_NO        = 0x611c29fb;   /* ... not */
RSI_GO        = 0x611c298e;   /* its held-OK reset to the row's panel */
RSI_111       = 0x611c29ad;   /* ... item 111's own */
RSI_NO        = 0x611c2a07;   /* ... nothing */   /* rgb-curves: the row-changed function's end (d2 1 -> 1, else 2) */   /* rgb-curves: lch_back after that call */
nf_get        = 0x60063380;
pg_back       = 0x611d07bd;
pgm_back      = 0x611c3710;
rsp_back      = 0x611c3cbd;
sf_stock      = 0x604be2aa;
wl_back       = 0x604b8d99;         /* ft8: after the work-list key read */
su_stock      = 0x604b97db;
prop_set      = 0x610cd5c4;
wb_shift      = 0x611d2941;
sc_back       = 0x610cdf0b;
sc_set        = 0x610cdf05;
sc_ref        = 0x61192d6c;
pu_back       = 0x611d04f2;
pe_back       = 0x611d05a2;
pe_ret        = 0x611d05b2;
rr_back       = 0x611356ec;
gx_back       = 0x610f601c;
pme_back      = 0x6125bed1;
ev_arg        = 0x6129b050;         /* ft1: the still set-up (Grainy Film's texture is made here) */
arw_back      = 0x611d0be8;
rv_469        = 0x611b21f2;
rv_back       = 0x611b2217;
stp_back      = 0x611b2021;
stp_end       = 0x611b2041;
str_lang      = 0x610f56bd;
str_back      = 0x610f56ac;
lc5_back      = 0x611d0a09;
f2c_obj       = 0x611c2ce8;
f2c_none      = 0x611c2d42;
bar_59        = 0x611d1057;
bar_5399      = 0x611d1074;
bar_none      = 0x611d1092;
rda_none      = 0x611d16ee;
rda_11        = 0x611d16e6;
rdb_none      = 0x611d175f;
rdb_11        = 0x611d1757;

color_resume  = 0x6051861a;
getter        = 0x60063380;
gui_get       = 0x610fd8ef;   /* border preview: the GUI's setting read (its cache, else the settings interface) */
fv_lab        = 0x611c782f;   /* fwver: a line's label into its record (a0 the viewer, d0 the record, a1 the label) */
fv_back       = 0x6120b69e;   /* fwver: the build's end, ret [d2,d3,a2,a3],84 */
gl_loop       = 0x611c78cc;   /* border preview: the line lookup's record loop */
gl_ret        = 0x611c7927;   /* and its retf */
trig          = 0x60415343;
trig_resume   = 0x6041521b;
get_tid       = 0x6003193e;
malloc        = 0x60024068;
free          = 0x6002409a;
LOCK          = 0x60075f73;   /* v0.28 halation: as the code block's xb_open */
UNLOCK        = 0x60075fbc;
AB_GET        = 0x6041a1f9;   /* #114 abkt.s: a setting's value by index (d0 id, d1 index, a0 store), `call ...,[],4` */
AB_SET        = 0x60063431;   /* #114 abkt.s: the camera's setter (d0 id, d1 index, a0 store, a1 value), `call ...,[d2,d3,a2,a3],40` */
WINMAP        = 0x60071018;
FLUSH         = 0x60070e69;
RES_SZ        = 0x601d7546;   /* better grain g1: the grain tile's size (resource 0x8001) */
RES_LD        = 0x604ce6c9;   /* its load into the texture builder's buffer */
TLD_BACK      = 0x604cf1a9;   /* after that call in the builder 0x604cf0b9 */
FD_DEC        = 0x6055aa5c;   /* #91: the camera's per-photo choice, a0 = request -> 1 Detail processing, 0 Drive Priority's */
FD2_BACK      = 0x60558046;   /* #91: after its call at 0x60558041 */
OS_FOPEN      = 0x608d4d22;
OS_FCLOSE     = 0x608d4d2b;
OS_FSEEK      = 0x608d4fb1;
OS_FTELL      = 0x608d4f47;
OS_FREAD      = 0x608d4eb7;
STATE         = 0x62b4dd16;
HLS_TID       = 0x62b4dd14;
SECBITS       = 0xa32de590;
MS_A          = 0x603692f8;
MS_B          = 0x60369300;
MS_C          = 0x60369308;
POOL          = 0xa2852000;
NEG_POOL      = 0x5d7ae000;
HMAX          = 0xae81;
MAGIC         = 0x42334d4f;
FILE_LEN      = 544;
HDR_LEN       = 32;
PAYLOAD_LEN   = 512;
CRC_TAIL      = 524;
stock_get     = 0x60b86de7;
stock_cnt     = 0x60b86e09;
stock_vbi     = 0x60b87031;
stock_default = 0x60b86e44;
manager       = 0x60bb528f;
sget          = 0x603f0111;
stock_init    = 0x6122393a;
stock_info    = 0x6122661b;
refresh       = 0x611b20ea;
facade        = 0x60b8696a;
cm_stock      = 0x60b8764c;   /* k2: the facade's Assign (entry 18), after cm_asg */
cm_rstock     = 0x60b871f3;   /* k6: the facade's Recall (entry 20), from cm_rcl */
cm_xstock     = 0x60b86aaf;   /* p2: the facade's Assign > Reset (entry 19), after cm_rst */
fwrite        = 0x608d4da9;
EMARK         = 680;
AXIS          = 684;
DIRTY         = 685;
STATUS        = 686;
EDK           = 687;
GLOW          = 688;
EMAGIC        = 0x45334d4f;
aget          = 0x603f039d;
GPTR          = 700;
GMAGIC        = 0x47334d4f;
GHDR          = 0x0b0ae031;
GDESC         = 0xa49ecdf8;
GSTOCK_P      = 0xa49ebe40;
GSTOCK_S      = 4022;
stock_isdef   = 0x6129bad6;
tone_next     = 0x60518fa4;
MX_BACK       = 0x6051485f;   /* colour mix: after the matrix function's row-scaling call */
MX_RET        = 0x605196fb;   /* colour mix: the matrix function's return in the development function (split toning's) */
mx_mul        = 0x60514290;   /* colour mix: the camera's 3 x 3 multiply (a0 out = a1 x d0, s16, 256 = 1.0) */
mx_row        = 0x605144ef;   /* colour mix: the camera's row scaling (a0 out <- a1, rows to 128) */
LPTR          = 708;
LIDX          = 712;
BKUP          = 720;
LKMAGIC       = 0x4b334d4f;
PFMAGIC       = 0x50334d4f;
PF_LEN        = 1632;
NMAGIC        = 0x4e334d4f;
NENT          = 720;
NPTR          = 800;
TTAB          = 816;
TORG          = 820;
TBUF          = 836;
stock_up      = 0x61223ef7;
stock_down    = 0x612241b6;
stock_event   = 0x61225d52;
stock_left    = 0x6122471c;
stock_right   = 0x61224c1c;
fx_back       = 0x60555e56;
fx_tail       = 0x60555ed6;
XPTR          = 692;
lv_x          = 0x6046b8ee;
lv_skip       = 0x6046b94f;
wt_back       = 0x605048c7;
XTAG          = 0x58000000;
SEL           = 0x6052cf39;
TMR_ARM       = 0x612970e8;   /* #75: start a timer (d0 id, d1 ms) */
sdl_hls_loop     = 0x60af0fff;
sdl_classifier   = 0x60af10da;
sdl_resume       = 0x60af1021;
sdl_next_receive = 0x60af10c6;
sdl_drive_status = 0x608e7b48;
sdl_heap_alloc   = 0x60dd92e0;
sdl_heap_tag     = 0x60de941d;
sdl_task_create  = 0x6004da3f;
sdl_task_start   = 0x60030899;
sdl_dly_tsk      = 0x60031581;
sdl_queue_send   = 0x6004d171;
sdl_ext_tsk      = 0x60031808;
scw_set       = 0x6128abe0;
stw_set       = 0x6128ab86;
stw_back      = 0x6128b2c6;
fb_gui_send = 0x611998ec;           /* native sendEvent(a0, message), CALLS entry */
fb_stock_dma     = 0x6020e7ff;
vsc_dma_back     = 0x6020e807;
vsc_osd_adr_back = 0x60211088;
vsc_osd_adr_skip = 0x6021111f;
EYE_WORD         = 0xa32c1c30;
fb_switch_service = 0x610c86ae;     /* service used by the stock creative dial position reader */
fb_dial_delta = 0x61084332;         /* native main/sub dial signed displacement */
fb_setting    = 0x603f0111;         /* stock setting read, without entering the Picture Mode facade */
ar_getv       = 0x61085dbb;         /* v0.27: the key dispatcher's plain setting getter (GetValue) */
ar_setv       = 0x61085d05;         /* v0.27: its setter pair (SetValue through the facade, as the dial handler) */
s2_cic_set    = 0x6054f8d2;         /* rec_raw_cic_start -> feed uncompressed BAYER12 descriptor to CIC */
s2_cic_param  = 0x604b3dff;         /* CIC session handle -> cic_param struct (+64) */
s2_pool_alloc = 0x60559346;         /* image pool allocator (pool 3 = 110..240 MB HiRes/RAW pool) */
s2_pool_free  = 0x6055943d;         /* image pool free */
s2_dma_copy   = 0x604b0d0b;         /* 64-bit hardware DMA memcpy (op=13) */
s2_send_event = 0x600460f2;         /* global UI/shutter event poster (call [d2],8) */
s2_post_event = 0x60415e53;         /* direct OS event queue poster (d0=ev, d1=param, a0=type; call [d2,d3,a2,a3],36) */
s2_limit_back = 0x60d07360;         /* getShootLimit resume after displaced mov 65536,d0 */
ar_vget       = 0x610834b1;         /* v0.27: the dispatcher's value read, assigned value: mov d2,d0; call getter; ret */
ar_vback      = 0x610833b8;         /* v0.27: the value read after its first 5 bytes (.hook_ag) */
dl_mexp       = 0x610865c5;         /* #37: non-zero while a Multiple Exposure frame can be deleted */
dl_mx         = 0x610b8397;         /* #37: live view's stock Delete press handler (deletes that frame) */
dl_fn         = 0x610a2407;         /* #37: live view's AF-ON press handler (runs the button function) */
dl_walk       = 0x610b9fe0;         /* #37: the state block walk's loop start (clr d3) */
dl_hit        = 0x610ba01a;         /* #37: the walk's end after .hook_dl's 5 bytes, an entry with a handler */
dl_none       = 0x610ba054;         /* #37: the walk's return (d0 = found) */
ex_back       = 0x60457580;         /* v0.27 EXIF: after the hook's 8 bytes */
ds_get        = 0x610cd5ac;         /* #54: the camera's data store, read: a0 buffer, d0 item, d1 length (call [],4) */
ds_put        = 0x610cd5c4;         /* #54: and write, marking the item changed: a1 0 as the camera's (call [d2,a2],16) */
/* custom crop modes (crop.s): where the stock switch cases continue after setting width and height */
cr_os_j       = 0x60c14d28;
cr_ta_j       = 0x60c15156;
cr_sa_j       = 0x60c0670e;
cr_sb_j       = 0x60c28c7b;
cr_sc_j       = 0x60c2ab68;
cr_pb_j       = 0x60c66889;
cr_gv0        = 0x610fd8ef;         /* the GUI getter (d0 id, a0 out) */
cr_ef         = 0x60060eff;         /* the store write's first call (replayed by cr_sin) */
cr_sin_back   = 0x6006118b;
cr_sb_back    = 0x60061214;
cr_pbk1_back  = 0x61113424;         /* crop round 9b: SimplePlayCommon after mov (2844,sp),d2; mov 78,a0 */
ex_tag        = 0x6042f92e;         /* #93: the shown photo's Exif tag text (d0 group, d1 tag, a0 copy to / 0, a1 its size) -> a0 */
cr_pq_back    = 0x60c7c18f;         /* crop round 10: the record-mode lookup after its first three */
cr_pqg_back   = 0x611133d5;         /* crop round 10: SimplePlayCommon's call 0x6110130d */
cr_lr_j       = 0x60bf2d2b;         /* the live view ratio switch: mov d0,(28,sp) (the height) */
cr_rc_j       = 0x60c0d35f;         /* ratioToConvertSize: mov d0,(4,a1); retf [],0 */
cr_oa_j       = 0x60c14b95;         /* getOutputAspect: mov d0,(16,sp) */
cr_spec_back  = 0x611cb253;         /* crop round 3: after the screen spec's ratio byte */
cr_dhm_back   = 0x60dc4bb7;         /* crop round 5: Set_Histogram_CalcMode after its entry */
cr_gar        = 0x60c14644;         /* #97: CapThr_ThroughImage::getAspectRatio (Image Aspect as it is; 10 / 1 / 3 in video) */
cr_za1_back   = 0x60c15488;         /* #97: getZoomArea after its getAspectRatio call */
cr_za2_back   = 0x60c13f9c;         /* #97: adjustZoomFrameLimitPos after the same call */
cr_szt        = 0x61577278;         /* #97: the Image Aspect screen's size records (5 x 266 B: 4:3, 16:9, 3:2, 1:1, 3:4) */
cr_szb        = 0x611f9660;         /* #97: its record loop after `add cr_szt,a1` (movhu (a1),d0: the record's ratio) */

cap_lock      = 0x60075f73;
cap_unlock    = 0x60075fbc;
ov_hold       = 0x6020f1c0;
fs_stock_update = 0x60205e6b;
fs_zaf_clock = 0x60023c05;
fs_stock_stop = 0x60205e40;
fs_th_check  = 0x601f61cd;
fs_th_resume = 0x601f1d6e;
fs_native_image = 0x60210fdb;
fs_native_skip = 0x60211000;
fs_native_level = 0x6021106c;
sb_reply_join = 0x6054c315;
os_fopen_ex = 0x608d60de;
dcf_regist_file = 0x608b69b9;
dcffnode_count = 0x608b5299;
dcffnode_get = 0x608b4b5a;
dcfnum_exec = 0x608b7dd1;
sb_sound_route = 0x6041aeae;
sb_shutter_sound = 0x60449dbb;
sb_play_raw = 0x60448d20;
sb_sound_stop = 0x60448f4c;
sb_wav_stock_resume = 0x6017bb25;
sb_wav_custom_join = 0x6017bb75;
sb_vol_resume = 0x60449f33;
sget = 0x60419315;
dr_stock_abs = 0x60306c12;
dr_stock_sync = 0x603076bc;
dr_stock_async = 0x60307bb3;
dr_stock_main = 0x6030850f;
dr_stock_sub = 0x603086cd;
dr_stock_abs2 = 0x60306c12;
dr_stock_mft_move = 0x602f42a2;
dr_stock_mft_move2 = 0x602f3ee9;
dr_stock_mft_ofs = 0x602f3ee9;
dr_stock_mft_ofs2 = 0x602f3ee9;
af_stock_return = 0x609a0e55;
sw_stock_fi = 0x60153ee1;
zaf_stock_lens_ptr = 0x602f3231;
zaf_eng_resume = 0x60902156;
zaf_llk1_resume = 0x6098fccb;
zaf_cap_resume = 0x6094e4e5;
zaf_disp_resume = 0x60950143;
zaf_lpos_resume = 0x609901bc;
zaf_lut_resume = 0x609525ea;



fb_touch_stock = 0x611998f8;
/* Cortex-A53 & ISC symbols (E147 v1.1 verified from 00_0100 disassembly) */
a53_pwr_sync   = 0x6004f3bd;
a53_pwr_qid    = 0x60043552;
a53_status     = 0x6005db25;
a53_cpu_rpc    = 0x60057501;
a53_isc_send   = 0x6004cf61;
a53_isc_recv   = 0x6004cf6f;
a53_isc_poll   = 0x60ad8031;
a53_isc_alloc  = 0x6004cf83;
a53_isc_free   = 0x6004cf8d;
a53_isc_attach = 0x6004cf97;
a53_isc_detach = 0x6004cfa1;
a53_sget_inner = 0x6041931e;
a53_sget_ret   = 0x6041931b;

PROVIDE(wifi_pw_module_on  = 0x61825592);
PROVIDE(wifi_pw_module_off = 0x618255dd);
PROVIDE(wifi_pw_dv_on      = 0x61825628);
PROVIDE(wifi_pw_dv_off     = 0x61825673);
PROVIDE(wifi_pw_sdio_on    = 0x618256be);
PROVIDE(wifi_pw_sdio_off   = 0x61825709);
