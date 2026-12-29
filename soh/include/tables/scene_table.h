/**
 * Scene Table
 *
 * DEFINE_SCENE should be used for all scenes (with or without a title card, see argument 2)
 *    - Argument 1: Name of the scene segment in spec
 *    - Argument 2: Name of the title card segment in spec, or `none` for no title card
 *    - Argument 3: Enum value for this scene
 *    - Argument 4: Scene draw config index
 *    - Argument 5: ? (Unknown)
 *    - Argument 6: ? (Unknown)
 */
/* 0x00 */ DEFINE_SCENE(ydan_scene, g_pn_06, SCENE_DEKU_TREE, SDC_DEKU_TREE, 1, 2)
/* 0x01 */ DEFINE_SCENE(ddan_scene, g_pn_08, SCENE_DODONGOS_CAVERN, SDC_DODONGOS_CAVERN, 1, 3)
/* 0x02 */ DEFINE_SCENE(bdan_scene, g_pn_07, SCENE_JABU_JABU, SDC_JABU_JABU, 1, 4)
/* 0x03 */ DEFINE_SCENE(Bmori1_scene, g_pn_01, SCENE_FOREST_TEMPLE, SDC_FOREST_TEMPLE, 2, 5)
/* 0x04 */ DEFINE_SCENE(HIDAN_scene, g_pn_03, SCENE_FIRE_TEMPLE, SDC_FIRE_TEMPLE, 2, 6)
/* 0x05 */ DEFINE_SCENE(MIZUsin_scene, g_pn_04, SCENE_WATER_TEMPLE, SDC_WATER_TEMPLE, 1, 7)
/* 0x06 */ DEFINE_SCENE(jyasinzou_scene, g_pn_05, SCENE_SPIRIT_TEMPLE, SDC_SPIRIT_TEMPLE, 1, 8)
/* 0x07 */ DEFINE_SCENE(HAKAdan_scene, g_pn_02, SCENE_SHADOW_TEMPLE, SDC_SHADOW_TEMPLE_AND_WELL, 2, 9)
/* 0x08 */ DEFINE_SCENE(HAKAdanCH_scene, g_pn_54, SCENE_BOTTOM_OF_THE_WELL, SDC_SHADOW_TEMPLE_AND_WELL, 2, 10)
/* 0x09 */ DEFINE_SCENE(ice_doukutu_scene, g_pn_10, SCENE_ICE_CAVERN, SDC_ICE_CAVERN, 0, 0)
/* 0x0A */ DEFINE_SCENE(ganon_scene, none, SCENE_GANONS_TOWER, SDC_DEFAULT, 2, 0)
/* 0x0B */ DEFINE_SCENE(men_scene, g_pn_11, SCENE_GERUDO_TRAINING_GROUND, SDC_GERUDO_TRAINING_GROUND, 0, 0)
/* 0x0C */ DEFINE_SCENE(gerudoway_scene, g_pn_49, SCENE_THIEVES_HIDEOUT, SDC_THIEVES_HIDEOUT, 0, 0)
/* 0x0D */ DEFINE_SCENE(ganontika_scene, g_pn_09, SCENE_INSIDE_GANONS_CASTLE, SDC_INSIDE_GANONS_CASTLE, 0, 0)
/* 0x0E */ DEFINE_SCENE(ganon_sonogo_scene, none, SCENE_GANONS_TOWER_COLLAPSE_INTERIOR, SDC_GANONS_TOWER_COLLAPSE_INTERIOR, 0, 0)
/* 0x0F */ DEFINE_SCENE(ganontikasonogo_scene, none, SCENE_INSIDE_GANONS_CASTLE_COLLAPSE, SDC_INSIDE_GANONS_CASTLE_COLLAPSE, 0, 0)
/* 0x10 */ DEFINE_SCENE(takaraya_scene, g_pn_51, SCENE_TREASURE_BOX_SHOP, SDC_DEFAULT, 0, 0)
/* 0x11 */ DEFINE_SCENE(ydan_boss_scene, none, SCENE_DEKU_TREE_BOSS, SDC_DEKU_TREE_BOSS, 0, 0)
/* 0x12 */ DEFINE_SCENE(ddan_boss_scene, none, SCENE_DODONGOS_CAVERN_BOSS, SDC_DEFAULT, 0, 0)
/* 0x13 */ DEFINE_SCENE(bdan_boss_scene, none, SCENE_JABU_JABU_BOSS, SDC_JABU_JABU, 0, 0)
/* 0x14 */ DEFINE_SCENE(moribossroom_scene, none, SCENE_FOREST_TEMPLE_BOSS, SDC_DEFAULT, 1, 0)
/* 0x15 */ DEFINE_SCENE(FIRE_bs_scene, none, SCENE_FIRE_TEMPLE_BOSS, SDC_FIRE_TEMPLE, 0, 0)
/* 0x16 */ DEFINE_SCENE(MIZUsin_bs_scene, none, SCENE_WATER_TEMPLE_BOSS, SDC_WATER_TEMPLE_BOSS, 0, 0)
/* 0x17 */ DEFINE_SCENE(jyasinboss_scene, none, SCENE_SPIRIT_TEMPLE_BOSS, SDC_DEFAULT, 0, 0)
/* 0x18 */ DEFINE_SCENE(HAKAdan_bs_scene, none, SCENE_SHADOW_TEMPLE_BOSS, SDC_SHADOW_TEMPLE_AND_WELL, 0, 0)
/* 0x19 */ DEFINE_SCENE(ganon_boss_scene, none, SCENE_GANONDORF_BOSS, SDC_DEFAULT, 0, 0)
/* 0x1A */ DEFINE_SCENE(ganon_final_scene, none, SCENE_GANONS_TOWER_COLLAPSE_EXTERIOR, SDC_GANONS_TOWER_COLLAPSE_EXTERIOR, 0, 0)
/* 0x1B */ DEFINE_SCENE(entra_scene, none, SCENE_MARKET_ENTRANCE_DAY, SDC_DEFAULT, 0, 0)
/* 0x1C */ DEFINE_SCENE(entra_n_scene, none, SCENE_MARKET_ENTRANCE_NIGHT, SDC_DEFAULT, 0, 0)
/* 0x1D */ DEFINE_SCENE(enrui_scene, none, SCENE_MARKET_ENTRANCE_RUINS, SDC_DEFAULT, 0, 0)
/* 0x1E */ DEFINE_SCENE(market_alley_scene, g_pn_18, SCENE_BACK_ALLEY_DAY, SDC_DEFAULT, 0, 0)
/* 0x1F */ DEFINE_SCENE(market_alley_n_scene, g_pn_18, SCENE_BACK_ALLEY_NIGHT, SDC_DEFAULT, 0, 0)
/* 0x20 */ DEFINE_SCENE(market_day_scene, g_pn_17, SCENE_MARKET_DAY, SDC_DEFAULT, 0, 0)
/* 0x21 */ DEFINE_SCENE(market_night_scene, g_pn_17, SCENE_MARKET_NIGHT, SDC_DEFAULT, 0, 0)
/* 0x22 */ DEFINE_SCENE(market_ruins_scene, g_pn_17, SCENE_MARKET_RUINS, SDC_DEFAULT, 0, 0)
/* 0x23 */ DEFINE_SCENE(shrine_scene, none, SCENE_TEMPLE_OF_TIME_EXTERIOR_DAY, SDC_DEFAULT, 0, 0)
/* 0x24 */ DEFINE_SCENE(shrine_n_scene, none, SCENE_TEMPLE_OF_TIME_EXTERIOR_NIGHT, SDC_DEFAULT, 0, 0)
/* 0x25 */ DEFINE_SCENE(shrine_r_scene, none, SCENE_TEMPLE_OF_TIME_EXTERIOR_RUINS, SDC_DEFAULT, 0, 0)
/* 0x26 */ DEFINE_SCENE(kokiri_home_scene, none, SCENE_KNOW_IT_ALL_BROS_HOUSE, SDC_DEFAULT, 0, 0)
/* 0x27 */ DEFINE_SCENE(kokiri_home3_scene, none, SCENE_TWINS_HOUSE, SDC_DEFAULT, 0, 0)
/* 0x28 */ DEFINE_SCENE(kokiri_home4_scene, none, SCENE_MIDOS_HOUSE, SDC_DEFAULT, 0, 0)
/* 0x29 */ DEFINE_SCENE(kokiri_home5_scene, none, SCENE_SARIAS_HOUSE, SDC_DEFAULT, 0, 0)
/* 0x2A */ DEFINE_SCENE(kakariko_scene, none, SCENE_KAKARIKO_CENTER_GUEST_HOUSE, SDC_DEFAULT, 0, 0)
/* 0x2B */ DEFINE_SCENE(kakariko3_scene, none, SCENE_BACK_ALLEY_HOUSE, SDC_DEFAULT, 0, 0)
/* 0x2C */ DEFINE_SCENE(shop1_scene, g_pn_23, SCENE_BAZAAR, SDC_DEFAULT, 0, 0)
/* 0x2D */ DEFINE_SCENE(kokiri_shop_scene, g_pn_19, SCENE_KOKIRI_SHOP, SDC_DEFAULT, 0, 0)
/* 0x2E */ DEFINE_SCENE(golon_scene, g_pn_20, SCENE_GORON_SHOP, SDC_DEFAULT, 0, 0)
/* 0x2F */ DEFINE_SCENE(zoora_scene, g_pn_21, SCENE_ZORA_SHOP, SDC_DEFAULT, 0, 0)
/* 0x30 */ DEFINE_SCENE(drag_scene, g_pn_24, SCENE_POTION_SHOP_KAKARIKO, SDC_DEFAULT, 0, 0)
/* 0x31 */ DEFINE_SCENE(alley_shop_scene, g_pn_24, SCENE_POTION_SHOP_MARKET, SDC_DEFAULT, 0, 0)
/* 0x32 */ DEFINE_SCENE(night_shop_scene, g_pn_56, SCENE_BOMBCHU_SHOP, SDC_DEFAULT, 0, 0)
/* 0x33 */ DEFINE_SCENE(face_shop_scene, g_pn_50, SCENE_HAPPY_MASK_SHOP, SDC_DEFAULT, 0, 0)
/* 0x34 */ DEFINE_SCENE(link_home_scene, none, SCENE_LINKS_HOUSE, SDC_DEFAULT, 0, 0)
/* 0x35 */ DEFINE_SCENE(impa_scene, none, SCENE_DOG_LADY_HOUSE, SDC_DEFAULT, 0, 0)
/* 0x36 */ DEFINE_SCENE(malon_stable_scene, g_pn_48, SCENE_STABLE, SDC_DEFAULT, 0, 0)
/* 0x37 */ DEFINE_SCENE(labo_scene, none, SCENE_IMPAS_HOUSE, SDC_DEFAULT, 0, 0)
/* 0x38 */ DEFINE_SCENE(hylia_labo_scene, g_pn_26, SCENE_LAKESIDE_LABORATORY, SDC_LAKESIDE_LABORATORY, 0, 0)
/* 0x39 */ DEFINE_SCENE(tent_scene, none, SCENE_CARPENTERS_TENT, SDC_DEFAULT, 0, 0)
/* 0x3A */ DEFINE_SCENE(hut_scene, g_pn_25, SCENE_GRAVEKEEPERS_HUT, SDC_DEFAULT, 0, 0)
/* 0x3B */ DEFINE_SCENE(daiyousei_izumi_scene, g_pn_13, SCENE_GREAT_FAIRYS_FOUNTAIN_MAGIC, SDC_GREAT_FAIRYS_FOUNTAIN, 0, 0)
/* 0x3C */ DEFINE_SCENE(yousei_izumi_tate_scene, g_pn_45, SCENE_FAIRYS_FOUNTAIN, SDC_FAIRYS_FOUNTAIN, 0, 0)
/* 0x3D */ DEFINE_SCENE(yousei_izumi_yoko_scene, g_pn_13, SCENE_GREAT_FAIRYS_FOUNTAIN_SPELLS, SDC_GREAT_FAIRYS_FOUNTAIN, 0, 0)
/* 0x3E */ DEFINE_SCENE(kakusiana_scene, none, SCENE_GROTTOS, SDC_GROTTOS, 0, 0)
/* 0x3F */ DEFINE_SCENE(hakaana_scene, none, SCENE_REDEAD_GRAVE, SDC_GRAVE_EXIT_LIGHT_SHINING, 0, 0)
/* 0x40 */ DEFINE_SCENE(hakaana2_scene, none, SCENE_GRAVE_WITH_FAIRYS_FOUNTAIN, SDC_FAIRYS_FOUNTAIN, 0, 0)
/* 0x41 */ DEFINE_SCENE(hakaana_ouke_scene, g_pn_44, SCENE_ROYAL_FAMILYS_TOMB, SDC_ROYAL_FAMILYS_TOMB, 0, 0)
/* 0x42 */ DEFINE_SCENE(syatekijyou_scene, g_pn_15, SCENE_SHOOTING_GALLERY, SDC_SHOOTING_GALLERY, 0, 0)
/* 0x43 */ DEFINE_SCENE(tokinoma_scene, g_pn_16, SCENE_TEMPLE_OF_TIME, SDC_TEMPLE_OF_TIME, 0, 0)
/* 0x44 */ DEFINE_SCENE(kenjyanoma_scene, g_pn_14, SCENE_CHAMBER_OF_THE_SAGES, SDC_CHAMBER_OF_THE_SAGES, 0, 0)
/* 0x45 */ DEFINE_SCENE(hairal_niwa_scene, g_pn_12, SCENE_CASTLE_COURTYARD_GUARDS_DAY, SDC_CASTLE_COURTYARD_GUARDS, 0, 0)
/* 0x46 */ DEFINE_SCENE(hairal_niwa_n_scene, g_pn_12, SCENE_CASTLE_COURTYARD_GUARDS_NIGHT, SDC_CASTLE_COURTYARD_GUARDS, 0, 0)
/* 0x47 */ DEFINE_SCENE(hiral_demo_scene, none, SCENE_CUTSCENE_MAP, SDC_DEFAULT, 0, 0)
/* 0x48 */ DEFINE_SCENE(hakasitarelay_scene, g_pn_57, SCENE_WINDMILL_AND_DAMPES_GRAVE, SDC_GRAVE_EXIT_LIGHT_SHINING, 0, 0)
/* 0x49 */ DEFINE_SCENE(turibori_scene, g_pn_46, SCENE_FISHING_POND, SDC_FISHING_POND, 0, 0)
/* 0x4A */ DEFINE_SCENE(nakaniwa_scene, g_pn_12, SCENE_CASTLE_COURTYARD_ZELDA, SDC_CALM_WATER, 0, 0)
/* 0x4B */ DEFINE_SCENE(bowling_scene, g_pn_47, SCENE_BOMBCHU_BOWLING_ALLEY, SDC_BOMBCHU_BOWLING_ALLEY, 0, 0)
/* 0x4C */ DEFINE_SCENE(souko_scene, none, SCENE_LON_LON_BUILDINGS, SDC_LON_LON_BUILDINGS, 0, 0)
/* 0x4D */ DEFINE_SCENE(miharigoya_scene, none, SCENE_MARKET_GUARD_HOUSE, SDC_MARKET_GUARD_HOUSE, 0, 0)
/* 0x4E */ DEFINE_SCENE(mahouya_scene, g_pn_24, SCENE_POTION_SHOP_GRANNY, SDC_POTION_SHOP_GRANNY, 0, 0)
/* 0x4F */ DEFINE_SCENE(ganon_demo_scene, none, SCENE_GANON_BOSS, SDC_OUTSIDE_GANONS_CASTLE, 0, 0)
/* 0x50 */ DEFINE_SCENE(kinsuta_scene, g_pn_22, SCENE_HOUSE_OF_SKULLTULA, SDC_DEFAULT, 0, 0)
/* 0x51 */ DEFINE_SCENE(spot00_scene, g_pn_27, SCENE_HYRULE_FIELD, SDC_HYRULE_FIELD, 0, 0)
/* 0x52 */ DEFINE_SCENE(spot01_scene, g_pn_28, SCENE_KAKARIKO_VILLAGE, SDC_KAKARIKO_VILLAGE, 0, 0)
/* 0x53 */ DEFINE_SCENE(spot02_scene, g_pn_29, SCENE_GRAVEYARD, SDC_DEFAULT, 0, 0)
/* 0x54 */ DEFINE_SCENE(spot03_scene, g_pn_30, SCENE_ZORAS_RIVER, SDC_ZORAS_RIVER, 0, 0)
/* 0x55 */ DEFINE_SCENE(spot04_scene, g_pn_31, SCENE_KOKIRI_FOREST, SDC_KOKIRI_FOREST, 0, 0)
/* 0x56 */ DEFINE_SCENE(spot05_scene, g_pn_52, SCENE_SACRED_FOREST_MEADOW, SDC_CALM_WATER, 0, 0)
/* 0x57 */ DEFINE_SCENE(spot06_scene, g_pn_32, SCENE_LAKE_HYLIA, SDC_LAKE_HYLIA, 0, 0)
/* 0x58 */ DEFINE_SCENE(spot07_scene, g_pn_33, SCENE_ZORAS_DOMAIN, SDC_ZORAS_DOMAIN, 0, 0)
/* 0x59 */ DEFINE_SCENE(spot08_scene, g_pn_34, SCENE_ZORAS_FOUNTAIN, SDC_ZORAS_FOUNTAIN, 0, 0)
/* 0x5A */ DEFINE_SCENE(spot09_scene, g_pn_35, SCENE_GERUDO_VALLEY, SDC_GERUDO_VALLEY, 0, 0)
/* 0x5B */ DEFINE_SCENE(spot10_scene, g_pn_36, SCENE_LOST_WOODS, SDC_LOST_WOODS, 0, 0)
/* 0x5C */ DEFINE_SCENE(spot11_scene, g_pn_55, SCENE_DESERT_COLOSSUS, SDC_DESERT_COLOSSUS, 0, 0)
/* 0x5D */ DEFINE_SCENE(spot12_scene, g_pn_53, SCENE_GERUDOS_FORTRESS, SDC_GERUDOS_FORTRESS, 0, 0)
/* 0x5E */ DEFINE_SCENE(spot13_scene, g_pn_37, SCENE_HAUNTED_WASTELAND, SDC_HAUNTED_WASTELAND, 0, 0)
/* 0x5F */ DEFINE_SCENE(spot15_scene, g_pn_38, SCENE_HYRULE_CASTLE, SDC_HYRULE_CASTLE, 0, 0)
/* 0x60 */ DEFINE_SCENE(spot16_scene, g_pn_39, SCENE_DEATH_MOUNTAIN_TRAIL, SDC_DEATH_MOUNTAIN_TRAIL, 0, 0)
/* 0x61 */ DEFINE_SCENE(spot17_scene, g_pn_40, SCENE_DEATH_MOUNTAIN_CRATER, SDC_DEATH_MOUNTAIN_CRATER, 0, 0)
/* 0x62 */ DEFINE_SCENE(spot18_scene, g_pn_41, SCENE_GORON_CITY, SDC_GORON_CITY, 0, 0)
/* 0x63 */ DEFINE_SCENE(spot20_scene, g_pn_42, SCENE_LON_LON_RANCH, SDC_LON_LON_RANCH, 0, 0)
/* 0x64 */ DEFINE_SCENE(ganon_tou_scene, g_pn_43, SCENE_OUTSIDE_GANONS_CASTLE, SDC_OUTSIDE_GANONS_CASTLE, 0, 0)
// Debug-only scenes
/* 0x65 */ DEFINE_SCENE(test01_scene, none, SCENE_TEST01, SDC_CALM_WATER, 0, 0)
/* 0x66 */ DEFINE_SCENE(besitu_scene, none, SCENE_BESITU, SDC_BESITU, 0, 0)
/* 0x67 */ DEFINE_SCENE(depth_test_scene, none, SCENE_DEPTH_TEST, SDC_DEFAULT, 0, 0)
/* 0x68 */ DEFINE_SCENE(syotes_scene, none, SCENE_SYOTES, SDC_DEFAULT, 0, 0)
/* 0x69 */ DEFINE_SCENE(syotes2_scene, none, SCENE_SYOTES2, SDC_DEFAULT, 0, 0)
/* 0x6A */ DEFINE_SCENE(sutaru_scene, none, SCENE_SUTARU, SDC_DEFAULT, 0, 0)
/* 0x6B */ DEFINE_SCENE(hairal_niwa2_scene, g_pn_12, SCENE_HAIRAL_NIWA2, SDC_CASTLE_COURTYARD_GUARDS, 0, 0)
/* 0x6C */ DEFINE_SCENE(sasatest_scene, none, SCENE_SASATEST, SDC_DEFAULT, 0, 0)
/* 0x6D */ DEFINE_SCENE(testroom_scene, none, SCENE_TESTROOM, SDC_DEFAULT, 0, 0)
/* 0x6E */ DEFINE_SCENE(test_level_scene, none, SCENE_TEST_LEVEL, SDC_DEFAULT, 0, 0)

// Rows below are appended/updated by tools/grid-scene-tool's exporter. Do not hand-edit
// within the markers - re-exporting the same project replaces its row in place.
// BEGIN GRID TOOL EXPORTS
/* 0x6F */ DEFINE_SCENE(grid_test_map_2_scene, none, SCENE_GRID_TEST_MAP_2, SDC_DEFAULT, 0, 0) // project c9921f35-39ee-4f22-9ba1-0d4faf051faa name grid_test_map_2
/* 0x70 */ DEFINE_SCENE(grid_test_map_3_scene, none, SCENE_GRID_TEST_MAP_3, SDC_DEFAULT, 0, 0) // project be808e85-65ea-41c7-be7f-551957e0706c name grid_test_map_3
/* 0x71 */ DEFINE_SCENE(grid_test_map_4_scene, none, SCENE_GRID_TEST_MAP_4, SDC_DEFAULT, 0, 0) // project be808e85-65ea-41c7-be7f-551957e0706c name grid_test_map_4
/* 0x72 */ DEFINE_SCENE(grid_test_map_7_scene, none, SCENE_GRID_TEST_MAP_7, SDC_DEFAULT, 0, 0) // project f33f8e57-d3d9-45bd-b21c-6b1712aeeea9 name grid_test_map_7
/* 0x73 */ DEFINE_SCENE(grid_test_map_8_scene, none, SCENE_GRID_TEST_MAP_8, SDC_DEFAULT, 0, 0) // project 0b8fa268-0943-42f2-87ee-30ad62f38ed2 name grid_test_map_8
/* 0x74 */ DEFINE_SCENE(grid_test_map_6_scene, none, SCENE_GRID_TEST_MAP_6, SDC_DEFAULT, 0, 0) // project be808e85-65ea-41c7-be7f-551957e0706c name grid_test_map_6
/* 0x75 */ DEFINE_SCENE(grid_test_map_9_scene, none, SCENE_GRID_TEST_MAP_9, SDC_DEFAULT, 0, 0) // project 1163bba5-6d7e-4b66-9dd5-4a092fe58e65 name grid_test_map_9
/* 0x76 */ DEFINE_SCENE(grid_test_map_10_scene, none, SCENE_GRID_TEST_MAP_10, SDC_DEFAULT, 0, 0) // project 836d09f3-4907-4615-a846-7d8c80e91e04 name grid_test_map_10
/* 0x77 */ DEFINE_SCENE(grid_test_map_11_scene, none, SCENE_GRID_TEST_MAP_11, SDC_DEFAULT, 0, 0) // project 5763a232-8e3d-4e88-a2a5-cc36c0facfa2 name grid_test_map_11
/* 0x78 */ DEFINE_SCENE(grid_test_map_12_scene, none, SCENE_GRID_TEST_MAP_12, SDC_DEFAULT, 0, 0) // project 32fde1b2-a885-4d60-81f6-6e1eb91f0950 name grid_test_map_12
/* 0x79 */ DEFINE_SCENE(grid_test_map_13_scene, none, SCENE_GRID_TEST_MAP_13, SDC_DEFAULT, 0, 0) // project 46b1c95b-691f-4014-b686-9af7e4f3d52c name grid_test_map_13
/* 0x7A */ DEFINE_SCENE(grid_test_map_14_scene, none, SCENE_GRID_TEST_MAP_14, SDC_DEFAULT, 0, 0) // project 63bce697-6a2e-45c3-8c79-94715191122f name grid_test_map_14
/* 0x7B */ DEFINE_SCENE(lumbridge_castle_test_1_scene, none, SCENE_LUMBRIDGE_CASTLE_TEST_1, SDC_DEFAULT, 0, 0) // project ea7aefd1-6872-457b-9b59-9a3d279c594c name lumbridge_castle_test_1
/* 0x7C */ DEFINE_SCENE(lumbridge_castle_scene, none, SCENE_LUMBRIDGE_CASTLE, SDC_DEFAULT, 0, 0) // project 5a0e0bf1-7f77-4b12-8787-010aadfaf3d9 name lumbridge_castle
/* 0x7D */ DEFINE_SCENE(terrain_f2p_greybox_scene, none, SCENE_TERRAIN_F2P_GREYBOX, SDC_DEFAULT, 0, 0) // terrain-bake terrain_f2p_greybox
/* 0x7E */ DEFINE_SCENE(ledge_hop_retest_scene, none, SCENE_LEDGE_HOP_RETEST, SDC_DEFAULT, 0, 0) // project c9b3bb46-990f-4554-ba9f-8d36ed226544 name ledge_hop_retest
/* 0x7F */ DEFINE_SCENE(terrain_f2p_greybox_merged_scene, none, SCENE_TERRAIN_F2P_GREYBOX_MERGED, SDC_DEFAULT, 0, 0) // terrain-bake terrain_f2p_greybox_merged
/* 0x80 */ DEFINE_SCENE(terrain_f2p_step2_scene, none, SCENE_TERRAIN_F2P_STEP2, SDC_DEFAULT, 0, 0) // terrain-bake terrain_f2p_step2
/* 0x81 */ DEFINE_SCENE(terrain_f2p_rooms_2x2_scene, none, SCENE_TERRAIN_F2P_ROOMS_2X2, SDC_DEFAULT, 0, 0) // fast64-terrain terrain_f2p_rooms_2x2
/* 0x82 */ DEFINE_SCENE(terrain_f2p_greybox_bpy_scene, none, SCENE_TERRAIN_F2P_GREYBOX_BPY, SDC_DEFAULT, 0, 0) // fast64-terrain terrain_f2p_greybox_bpy
/* 0x83 */ DEFINE_SCENE(terrain_f2p_settlement_scene, none, SCENE_TERRAIN_F2P_SETTLEMENT, SDC_DEFAULT, 0, 0) // terrain-bake terrain_f2p_settlement
/* 0x84 */ DEFINE_SCENE(lumbridge_settlement_x3_scene, none, SCENE_LUMBRIDGE_SETTLEMENT_X3, SDC_DEFAULT, 0, 0) // project f5829f51-1d67-41a3-815c-2c1a3306ada8 name lumbridge_settlement_x3
/* 0x85 */ DEFINE_SCENE(castle_cam_slab_scene, none, SCENE_CASTLE_CAM_SLAB, SDC_DEFAULT, 0, 0) // project c39f76fc-6263-446f-b84b-7601cc1b3d9f name castle_cam_slab
/* 0x86 */ DEFINE_SCENE(castle_cam_ceiling_scene, none, SCENE_CASTLE_CAM_CEILING, SDC_DEFAULT, 0, 0) // project 46b3f624-ff9d-4a3e-ae2d-9c5031cf5fe1 name castle_cam_ceiling
/* 0x87 */ DEFINE_SCENE(castle_cam_both_scene, none, SCENE_CASTLE_CAM_BOTH, SDC_DEFAULT, 0, 0) // project e4eba7bf-e016-470d-9d98-19856d0cae17 name castle_cam_both
/* 0x88 */ DEFINE_SCENE(terrain_f2p_seam_bad_scene, none, SCENE_TERRAIN_F2P_SEAM_BAD, SDC_DEFAULT, 0, 0) // terrain-bake terrain_f2p_seam_bad
/* 0x89 */ DEFINE_SCENE(terrain_f2p_seam_good_scene, none, SCENE_TERRAIN_F2P_SEAM_GOOD, SDC_DEFAULT, 0, 0) // terrain-bake terrain_f2p_seam_good
/* 0x8A */ DEFINE_SCENE(terrain_f2p_settlement_sealed_scene, none, SCENE_TERRAIN_F2P_SETTLEMENT_SEALED, SDC_DEFAULT, 0, 0) // terrain-bake terrain_f2p_settlement_sealed
/* 0x8B */ DEFINE_SCENE(arch_cut_bench_100_scene, none, SCENE_ARCH_CUT_BENCH_100, SDC_DEFAULT, 0, 0) // project aa10692d-6739-455f-a1b3-52660d3136b0 name arch_cut_bench_100
/* 0x8C */ DEFINE_SCENE(rs_props_p2_host_scene, none, SCENE_RS_PROPS_P2_HOST, SDC_DEFAULT, 0, 0) // hand-merge rs_props_p2_host
/* 0x8D */ DEFINE_SCENE(lumbridge_lintel_none_scene, none, SCENE_LUMBRIDGE_LINTEL_NONE, SDC_DEFAULT, 0, 0) // project 95414382-a11a-4c3c-a603-df0cbab3e4e5 name lumbridge_lintel_none
/* 0x8E */ DEFINE_SCENE(lumbridge_scale_44_scene, none, SCENE_LUMBRIDGE_SCALE_44, SDC_DEFAULT, 0, 0) // project c3bf16bd-ce2e-404c-80b0-f8c230466e69 name lumbridge_scale_44
/* 0x8F */ DEFINE_SCENE(lumbridge_lintel_half_scene, none, SCENE_LUMBRIDGE_LINTEL_HALF, SDC_DEFAULT, 0, 0) // project ce85f467-a5c4-4d76-bc9f-1f1dffd03fec name lumbridge_lintel_half
/* 0x90 */ DEFINE_SCENE(rs_area_p3_scene, none, SCENE_RS_AREA_P3, SDC_DEFAULT, 0, 0) // hand-merge rs_area_p3 (sturdy-bassoon#79 P3b)
/* 0x91 */ DEFINE_SCENE(draynor_village_3_scene, none, SCENE_DRAYNOR_VILLAGE_3, SDC_DEFAULT, 0, 0) // project 4eb53b4e-4dd3-44cb-a74a-948775383bae name draynor_village_3
/* 0x92 */ DEFINE_SCENE(vert_probe_scene, none, SCENE_VERT_PROBE, SDC_DEFAULT, 0, 0) // hand-authored vertical-traversal probe (sturdy-bassoon#134)
/* 0x93 */ DEFINE_SCENE(step_warp_fixture_scene, none, SCENE_STEP_WARP_FIXTURE, SDC_DEFAULT, 0, 0) // project b29249a3-a38d-403b-8ec2-26433c994a6c name step_warp_fixture
/* 0x94 */ DEFINE_SCENE(underground_entry_overworld_scene, none, SCENE_UNDERGROUND_ENTRY_OVERWORLD, SDC_DEFAULT, 0, 0) // project 4a8f1c2e-148a-4d0e-9a11-0f3c2b7e1a01 name underground_entry_overworld
/* 0x95 */ DEFINE_SCENE(underground_entry_basements_scene, none, SCENE_UNDERGROUND_ENTRY_BASEMENTS, SDC_DEFAULT, 0, 0) // project 4a8f1c2e-148b-4d0e-9a11-0f3c2b7e1a02 name underground_entry_basements
/* 0x96 */ DEFINE_SCENE(local_fixture_0_scene, none, SCENE_LOCAL_FIXTURE_0, SDC_DEFAULT, 0, 0) // local fixture slot 0: reserved, filled from a gitignored folder (GridToolSceneRegistry.cpp)
/* 0x97 */ DEFINE_SCENE(local_fixture_1_scene, none, SCENE_LOCAL_FIXTURE_1, SDC_DEFAULT, 0, 0) // local fixture slot 1: reserved, filled from a gitignored folder (GridToolSceneRegistry.cpp)
/* 0x98 */ DEFINE_SCENE(local_fixture_2_scene, none, SCENE_LOCAL_FIXTURE_2, SDC_DEFAULT, 0, 0) // local fixture slot 2: reserved, filled from a gitignored folder (GridToolSceneRegistry.cpp)
/* 0x99 */ DEFINE_SCENE(local_fixture_3_scene, none, SCENE_LOCAL_FIXTURE_3, SDC_DEFAULT, 0, 0) // local fixture slot 3: reserved, filled from a gitignored folder (GridToolSceneRegistry.cpp)
/* 0x9A */ DEFINE_SCENE(local_fixture_4_scene, none, SCENE_LOCAL_FIXTURE_4, SDC_DEFAULT, 0, 0) // local fixture slot 4: reserved, filled from a gitignored folder (GridToolSceneRegistry.cpp)
/* 0x9B */ DEFINE_SCENE(local_fixture_5_scene, none, SCENE_LOCAL_FIXTURE_5, SDC_DEFAULT, 0, 0) // local fixture slot 5: reserved, filled from a gitignored folder (GridToolSceneRegistry.cpp)
/* 0x9C */ DEFINE_SCENE(local_fixture_6_scene, none, SCENE_LOCAL_FIXTURE_6, SDC_DEFAULT, 0, 0) // local fixture slot 6: reserved, filled from a gitignored folder (GridToolSceneRegistry.cpp)
/* 0x9D */ DEFINE_SCENE(local_fixture_7_scene, none, SCENE_LOCAL_FIXTURE_7, SDC_DEFAULT, 0, 0) // local fixture slot 7: reserved, filled from a gitignored folder (GridToolSceneRegistry.cpp)
/* 0x9E */ DEFINE_SCENE(carve_collision_test_scene, none, SCENE_CARVE_COLLISION_TEST, SDC_DEFAULT, 0, 0) // project fe2320b0-4510-48fa-9e70-50ef0cfd0678 name carve_collision_test
/* 0x9F */ DEFINE_SCENE(hands_climb_179_bench_copy_scene, none, SCENE_HANDS_CLIMB_179_BENCH_COPY, SDC_DEFAULT, 0, 0) // project 1790a991-0000-4000-8000-0000000b0179 name hands_climb_179_bench_copy
/* 0xA0 */ DEFINE_SCENE(lumbridge_castle_traversal_scene, none, SCENE_LUMBRIDGE_CASTLE_TRAVERSAL, SDC_DEFAULT, 0, 0) // hand-frozen lumbridge_castle_traversal: lumbridge_castle with its staircases (sturdy-bassoon#173)
/* 0xA1 */ DEFINE_SCENE(storey_classes_178_scene, none, SCENE_STOREY_CLASSES_178, SDC_DEFAULT, 0, 0) // project fc7008b5-fdbf-4201-9e4d-6675a06f5fe8 name storey_classes_178
/* 0xA2 */ DEFINE_SCENE(world_export_173_scene, none, SCENE_WORLD_EXPORT_173, SDC_DEFAULT, 0, 0) // world world_export_173 name world_export_173
/* 0xA3 */ DEFINE_SCENE(f2p_overworld_scene, none, SCENE_F2P_OVERWORLD, SDC_DEFAULT, 0, 0) // world f2p name f2p_overworld
/* 0xA4 */ DEFINE_SCENE(storey_heights_in_game_178_scene, none, SCENE_STOREY_HEIGHTS_IN_GAME_178, SDC_DEFAULT, 0, 0) // hand-frozen storey_heights_in_game_178: #178 slice 3's staircase and warp test scene (sturdy-bassoon#178)
/* 0xA5 */ DEFINE_SCENE(storey_classes_178_s2_scene, none, SCENE_STOREY_CLASSES_178_S2, SDC_DEFAULT, 0, 0) // project c0c0178c-0178-4000-8000-000000000052 name storey_classes_178_s2
/* 0xA6 */ DEFINE_SCENE(storey_classes_178_s2_rays_scene, none, SCENE_STOREY_CLASSES_178_S2_RAYS, SDC_DEFAULT, 0, 0) // project c0c0178c-0178-4000-8000-000000000053 name storey_classes_178_s2_rays
/* 0xA7 */ DEFINE_SCENE(stairs_warps_f3_173_scene, none, SCENE_STAIRS_WARPS_F3_173, SDC_DEFAULT, 0, 0) // project f1730000-0000-4000-8000-0000000000f3 name stairs_warps_f3_173
/* 0xA8 */ DEFINE_SCENE(world_export_west_173_synthetic_scene, none, SCENE_WORLD_EXPORT_WEST_173_SYNTHETIC, SDC_DEFAULT, 0, 0) // project e1730000-0000-4000-8000-0000000000e1 name world_export_west_173_synthetic
/* 0xA9 */ DEFINE_SCENE(f5_cellar_173_scene, none, SCENE_F5_CELLAR_173, SDC_DEFAULT, 0, 0) // project f1730000-0000-4000-8000-0000000000f5 name f5_cellar_173
/* 0xAA */ DEFINE_SCENE(terrain_f2p_fog_scene, none, SCENE_TERRAIN_F2P_FOG, SDC_DEFAULT, 0, 0) // terrain-bake terrain_f2p_fog
/* 0xAB */ DEFINE_SCENE(kind_bench_scene, none, SCENE_KIND_BENCH, SDC_DEFAULT, 0, 0) // project be4c0217-0000-4000-8000-00000000be4c name kind_bench
/* 0xAC */ DEFINE_SCENE(sounds_276_scene, none, SCENE_SOUNDS_276, SDC_DEFAULT, 0, 0) // project 52760276-0276-4000-8000-000000000276 name sounds_276
/* 0xAD */ DEFINE_SCENE(boat_docks_282_scene, none, SCENE_BOAT_DOCKS_282, SDC_DEFAULT, 0, 0) // project 8a0dd776-0163-40b3-b9fe-a6176850128e name boat_docks_282
/* 0xAE */ DEFINE_SCENE(tempor_tantrum_scene, none, SCENE_TEMPOR_TANTRUM, SDC_DEFAULT, 0, 0) // world tempor_tantrum_289 name tempor_tantrum
/* 0xAF */ DEFINE_SCENE(scene_314_rs_npc_line_up_scene, none, SCENE_SCENE_314_RS_NPC_LINE_UP, SDC_DEFAULT, 0, 0) // project a3140000-0314-4000-8000-000000000314 name scene_314_rs_npc_line_up
/* 0xB0 */ DEFINE_SCENE(scene_335_rs_npc_line_up_limbs_only_scene, none, SCENE_SCENE_335_RS_NPC_LINE_UP_LIMBS_ONLY, SDC_DEFAULT, 0, 0) // project c03b1226-24d9-4017-8045-f9b674f6e1a7 name scene_335_rs_npc_line_up_limbs_only
/* 0xB1 */ DEFINE_SCENE(characters_333_scene, none, SCENE_CHARACTERS_333, SDC_DEFAULT, 0, 0) // project 33300000-0333-4000-8000-000000000333 name characters_333
/* 0xB2 */ DEFINE_SCENE(varrock_sewers_scene, none, SCENE_VARROCK_SEWERS, SDC_DEFAULT, 0, 0) // project 5e3e2500-0000-4000-8000-0000000d0001 name varrock_sewers
/* 0xB3 */ DEFINE_SCENE(test_dungeon_scene, none, SCENE_TEST_DUNGEON, SDC_DEFAULT, 0, 0) // project 5e3e2500-0000-4000-8000-0000000d0002 name test_dungeon
/* 0xB4 */ DEFINE_SCENE(lumbridge_scene, none, SCENE_LUMBRIDGE, SDC_DEFAULT, 0, 0) // project a270d846-de6a-4bc3-aa62-911da1f91f65 name lumbridge
// END GRID TOOL EXPORTS