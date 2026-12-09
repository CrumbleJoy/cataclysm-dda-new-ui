# mod 清册（自动生成）

> 由 `tools/gen_inventory.py` 扫描 `CataslysmDDA 0.i稳定版整合包/data/mods` 生成，请勿手改；新增/删除 mod 后重新运行脚本。

- 目录总数：**195**
- 可玩 mod 目录（有 modinfo）：**113**，modinfo 条目 **287** 个
- 纯贴图覆盖目录（只有 `mod_tileset.json`、无 `modinfo.json`）：**82**
- 含 Lua 脚本的 mod：**0** 个
- 标记 `obsolete` 的条目：**7** 个

## 分类分布（按 mod 目录计，一级 mod 为准）

| category | 目录数 |
|---|---|
| content | 25 |
| misc_additions | 18 |
| total_conversion | 11 |
| rebalance | 10 |
| items | 9 |
| misc | 7 |
| graphical | 6 |
| creatures | 6 |
| (未标注) | 5 |
| accessibility | 4 |
| vehicles | 3 |
| monsters | 3 |
| monster_exclude | 2 |
| buildings | 2 |
| magical | 1 |
| touhou | 1 |

## 完整清单

> 列说明：`附属` = 同一 modinfo 数组里除主条目外的覆盖/附加条目数；`体积` = 文本 KB / 媒体 KB（媒体不进 git）；`Lua` = .lua 文件数。

| # | 目录 | 主 id | 名称 | 分类 | 依赖 | 体积(文本/媒体KB) | Lua | 备注 |
|---|---|---|---|---|---|---|---|---|
| 1 | `0.I车载冰箱.冰柜.货架（1.3）` | `车载冰箱.冰柜.货架` | 车载冰箱.冰柜.货架 | vehicles | dda | 20/21 | 0 |  |
| 2 | `[0.i,CCB,]更多行动模式` | `coffee_更多行动方式` | 更多行动方式 | items | dda | 4/0 | 0 |  |
| 3 | `[0.i,CCB,实验]让投掷再次伟大！(0.5版)[喵星降落]` | `throwing_great_again` | 让投掷再次伟大！ | monsters | dda | 3/0 | 0 |  |
| 4 | `[0.i,CCB,实验]（0.5变异版）根据技能等级提升属性[喵星降落]` | `skill_based_stats` | 变异版根据技能等级提升属性！ | monsters | dda | 3/0 | 0 |  |
| 5 | `[0.i,CCB]翻箱倒柜` | `TCW_Rummaging` | [<color_yellow>功能性</color>]翻箱倒柜 | misc_additions | dda | 19/36 | 0 | 附属 39 |
| 6 | `[DSR]死亡搁浅-装备与任务_0.I` | `DSR` | [DSR]死亡搁浅-装备与任务 | — | dda | 706/35 | 0 |  |
| 7 | `[MMC]敌对派系装备追加_NORATANK_0.I（修复贴图失效）` | `NORATANK` | [MMC]敌对派系装备追加 | — | dda | 1352/232 | 0 |  |
| 8 | `Absolutely_No_Fungus` | `No_Fungus` | 移除真菌怪物和区域 | monster_exclude | dda | 1/0 | 0 |  |
| 9 | `Additional_buildings` | `Additional_buildings` | Oa的新增建筑 | buildings | dda | 133/0 | 0 |  |
| 10 | `AdvancedGear_CDDA_Mod` | — | — | — | — | 15/202 | 0 | 纯贴图目录（无 modinfo） |
| 11 | `Aftershock` | `aftershock` | Aftershock | content | dda | 2801/393 | 0 | obsolete |
| 12 | `aftershock_exoplanet` | `aftershock_exoplanet` | Aftershock: Exoplanet | total_conversion | dda | 3051/5 | 0 |  |
| 13 | `alt_map_key` | `alt_map_key` | Alternative Map Key | misc_additions | dda | 283/0 | 0 |  |
| 14 | `amplified_player_features` | — | — | — | — | 19/36 | 0 | 纯贴图目录（无 modinfo） |
| 15 | `Animatronics` | — | — | — | — | 5/65 | 0 | 纯贴图目录（无 modinfo） |
| 16 | `Arcana` | `Arcana` | <color_cyan>奥术与魔法物品</color> | content | dda | 2922/331 | 0 |  |
| 17 | `Arcana_Technoclysm_CN` | `arcana-technoclysm` | 奥术科技灾变 | magical | dda, Arcana | 34/0 | 0 |  |
| 18 | `Armor_Up_Survivor_Expansion` | — | — | — | — | 1/8 | 0 | 纯贴图目录（无 modinfo） |
| 19 | `Arsenal_Breach` | — | — | — | — | 1/1 | 0 | 纯贴图目录（无 modinfo） |
| 20 | `Artyom_Emporium_v.1` | — | — | — | — | 18/82 | 0 | 纯贴图目录（无 modinfo） |
| 21 | `Ascension` | — | — | — | — | 1/21 | 0 | 纯贴图目录（无 modinfo） |
| 22 | `Backrooms` | `backrooms` | The Backrooms | total_conversion | dda | 268/0 | 0 |  |
| 23 | `Battle_Maid_Redux` | — | — | — | — | 7/29 | 0 | 纯贴图目录（无 modinfo） |
| 24 | `BL9-100__monster_resilience_version` | — | — | — | — | 15/412 | 0 | 纯贴图目录（无 modinfo） |
| 25 | `BL9-140__monster_resilience_version` | — | — | — | — | 15/412 | 0 | 纯贴图目录（无 modinfo） |
| 26 | `BL9-175__monster_resilience_version` | — | — | — | — | 15/412 | 0 | 纯贴图目录（无 modinfo） |
| 27 | `BlazeIndustries` | — | — | — | — | 13/107 | 0 | 纯贴图目录（无 modinfo） |
| 28 | `blazemod` | `blazemod` | 载具增强包 | vehicles | dda | 384/535 | 0 |  |
| 29 | `BombasticPerks` | `bombastic_perks` | Bombastic Perks | misc_additions | dda | 235/0 | 0 |  |
| 30 | `Bootleg_Walkers` | — | — | — | — | 2/25 | 0 | 纯贴图目录（无 modinfo） |
| 31 | `cbm_slots` | `cbm_slots` | Bionic Slots | rebalance | dda | 0/0 | 0 |  |
| 32 | `CDDA_Sierra_Madre_mod` | — | — | — | — | 4/83 | 0 | 纯贴图目录（无 modinfo） |
| 33 | `CDDA_Sierra_Madre_mod-bright-nights-version` | — | — | — | — | 4/83 | 0 | 纯贴图目录（无 modinfo） |
| 34 | `CDDA_日式角色扮演游戏角色图块_0.I` | `jrpg_like_character_tile` | 复古JRPG风格角色贴图 | graphical | dda | 161/710 | 0 |  |
| 35 | `CDDA关技能遗忘mod` | `no_skill_rust` | No Skill Rust | rebalance | dda | 1/0 | 0 |  |
| 36 | `Civilian_Salvaged_Robots_V_0_1` | — | — | — | — | 2/7 | 0 | 纯贴图目录（无 modinfo） |
| 37 | `classic_zombies` | `classic_zombies` | Dark Days of the Dead | total_conversion | dda | 65/0 | 0 | 附属 15 |
| 38 | `Community_Aftershock` | — | — | — | — | 14/126 | 0 | 纯贴图目录（无 modinfo） |
| 39 | `CrazyCataclysm` | — | — | — | — | 3/34 | 0 | 纯贴图目录（无 modinfo） |
| 40 | `CrazyCataclysm（修复贴图失效）` | `crazy_cataclysm` | Crazy Cataclysm | misc_additions | dda | 116/34 | 0 | 附属 2 |
| 41 | `CRT_EXPANSION` | — | — | — | — | 13/130 | 0 | 纯贴图目录（无 modinfo） |
| 42 | `dda` | `dda` | Dark Days Ahead | content | — | 0/0 | 0 |  |
| 43 | `dda_tutorial` | `dda_tutorial` | Tutorial | content | — | 42/0 | 0 | obsolete |
| 44 | `deadly_bites` | `deadly_bites` | Deadly Zombie Virus | misc_additions | dda | 7/0 | 0 | 附属 1 |
| 45 | `Defense_Mode` | `defense_mode` | Defense Mode | total_conversion | dda | 245/0 | 0 | obsolete |
| 46 | `desert_region` | `desertpack` | Desert Region | content | dda | 139/131 | 0 | 附属 3 |
| 47 | `DinoMod` | `DinoMod` | DinoMod | creatures | dda | 1486/398 | 0 |  |
| 48 | `DinoMod_Extended` | — | — | — | — | 2/109 | 0 | 纯贴图目录（无 modinfo） |
| 49 | `Dorf_Life` | — | — | — | — | 5/87 | 0 | 纯贴图目录（无 modinfo） |
| 50 | `Dried_Fruits` | — | — | — | — | 3/11 | 0 | 纯贴图目录（无 modinfo） |
| 51 | `ELN_伊尔瓦之民MODv1.6` | `ELN_MOD` | <color_cyan>[ELN]伊尔瓦之民 MOD · Elona 角色与装备… | misc_additions | dda | 627/124 | 0 |  |
| 52 | `Engineering_Essentials` | — | — | — | — | 2/9 | 0 | 纯贴图目录（无 modinfo） |
| 53 | `EW_Pack` | — | — | — | — | 2/9 | 0 | 纯贴图目录（无 modinfo） |
| 54 | `Expanded_Archery_Temp_Lite_Version` | — | — | — | — | 2/5 | 0 | 纯贴图目录（无 modinfo） |
| 55 | `Expansion_Tefnut` | — | — | — | — | 18/174 | 0 | 纯贴图目录（无 modinfo） |
| 56 | `extra_mut_scen` | `extra_mut_scens` | Extra Mutated Scenarios | misc_additions | dda | 47/0 | 0 |  |
| 57 | `Fallout-CDDA-BrightNights` | — | — | — | — | 34/255 | 0 | 纯贴图目录（无 modinfo） |
| 58 | `Fallout_CDDA` | — | — | — | — | 34/255 | 0 | 纯贴图目录（无 modinfo） |
| 59 | `Foxmod_DDA` | — | — | — | — | 2/11 | 0 | 纯贴图目录（无 modinfo） |
| 60 | `future_armory` | — | — | — | — | 2/14 | 0 | 纯贴图目录（无 modinfo） |
| 61 | `Generic_Guns` | `generic_guns` | Generic Guns | accessibility | dda | 308/177 | 0 |  |
| 62 | `GourmandsGraces` | — | — | — | — | 3/8 | 0 | 纯贴图目录（无 modinfo） |
| 63 | `Growable_pots` | — | — | — | — | 3/11 | 0 | 纯贴图目录（无 modinfo） |
| 64 | `H_mod_0.3.1_I候选(DS汉化)` | `basic_cubi_speech` | <color_light_red>基础特殊淫魔台词</color> | misc_additions | mod_hentai_reloaded_jpv_r18_port | 544/78 | 0 | 附属 3 |
| 65 | `H_Zombie` | `hentai_zombie_r18` | 娘化丧尸 | graphical | — | 16/216 | 0 |  |
| 66 | `hobby_tempadd_SHP_aircraft` | `hobby_tempadd_SHP_aircraft` | 追加 - 航空器工程学 | misc_additions | dda | 1/0 | 0 | 附属 1 |
| 67 | `innawood` | `innawood` | Innawood | total_conversion | dda | 557/0 | 0 |  |
| 68 | `Isolation-Protocol` | `Isolation_Protocol` | Isolation Protocol | total_conversion | dda | 163/0 | 0 |  |
| 69 | `i实验车辆上命中回复（0.1版本）` | `terror_hunter_mod` | i实验车辆上命中回复（0.1版本） | monsters | dda | 3/0 | 0 |  |
| 70 | `jianniang 0.i` | `jianniang` | <color_blue>舰娘</color> | content | dda | 97/21 | 0 |  |
| 71 | `Jury_Rigged_Robots` | — | — | — | — | 2/25 | 0 | 纯贴图目录（无 modinfo） |
| 72 | `Kawaii_New1.2 I侯选` | `Kawaii外观` | <color_light_cyan>Kawaii</color>[外观] | misc_additions | — | 189/113 | 0 | 附属 1 |
| 73 | `Limb_WIP` | `limb_wip` | Work in Progress Limb Stuff | misc | dda | 217/0 | 0 |  |
| 74 | `Locked_and_Loaded` | — | — | — | — | 2/7 | 0 | 纯贴图目录（无 modinfo） |
| 75 | `M_Agent_Bandits` | — | — | — | — | 2/56 | 0 | 纯贴图目录（无 modinfo） |
| 76 | `M_Airdrops_and_Alchemy` | — | — | — | — | 0/6 | 0 | 纯贴图目录（无 modinfo） |
| 77 | `M_Blazemod_Extension` | — | — | — | — | 1/4 | 0 | 纯贴图目录（无 modinfo） |
| 78 | `M_Nimian_Manufacture` | — | — | — | — | 3/19 | 0 | 纯贴图目录（无 modinfo） |
| 79 | `MA` | `MA` | Massachusetts | total_conversion | dda | 8896/134 | 0 |  |
| 80 | `Magiclysm` | `magiclysm` | Magiclysm | content | dda | 3472/746 | 0 | 附属 1 |
| 81 | `Make_Bows_Great_Again` | — | — | — | — | 6/20 | 0 | 纯贴图目录（无 modinfo） |
| 82 | `Malkeus_Enhancement_Mod` | — | — | — | — | 1/5 | 0 | 纯贴图目录（无 modinfo） |
| 83 | `Medieval_Mod_Reborn` | — | — | — | — | 2/12 | 0 | 纯贴图目录（无 modinfo） |
| 84 | `Megacity` | `megacity_mod` | Megacity | total_conversion | dda | 4/0 | 0 | 附属 7 |
| 85 | `Megafauna` | `megafauna` | Megafauna | creatures | dda | 110/115 | 0 |  |
| 86 | `MindOverMatter` | `mindovermatter` | Mind Over Matter | content | dda | 3828/0 | 0 |  |
| 87 | `Mining_Mod` | — | — | — | — | 3/65 | 0 | 纯贴图目录（无 modinfo） |
| 88 | `Mining_Mod_BN` | — | — | — | — | 3/65 | 0 | 纯贴图目录（无 modinfo） |
| 89 | `Miscellaneous_Magiclysm_Expansions` | — | — | — | — | 1/4 | 0 | 纯贴图目录（无 modinfo） |
| 90 | `miso_Touhou` | — | — | — | — | 6/41 | 0 | 纯贴图目录（无 modinfo） |
| 91 | `miso_Touyou` | — | — | — | — | 8/47 | 0 | 纯贴图目录（无 modinfo） |
| 92 | `MMA` | `MMA` | Mythical Martial Arts | misc_additions | dda | 73/0 | 0 |  |
| 93 | `Modern_Weapons_Pack_Expanded` | — | — | — | — | 12/49 | 0 | 纯贴图目录（无 modinfo） |
| 94 | `Modular_Turrets` | — | — | — | — | 6/34 | 0 | 纯贴图目录（无 modinfo） |
| 95 | `More_Locations` | — | — | — | — | 5/121 | 0 | 纯贴图目录（无 modinfo） |
| 96 | `More_Makeshift_Stuff` | — | — | — | — | 7/45 | 0 | 纯贴图目录（无 modinfo） |
| 97 | `More_Military` | — | — | — | — | 2/17 | 0 | 纯贴图目录（无 modinfo） |
| 98 | `Morlock_Village` | — | — | — | — | 1/8 | 0 | 纯贴图目录（无 modinfo） |
| 99 | `MST_Extra` | — | — | — | — | 13/193 | 0 | 纯贴图目录（无 modinfo） |
| 100 | `MST_Extra_BN` | — | — | — | — | 13/193 | 0 | 纯贴图目录（无 modinfo） |
| 101 | `MSX++UnDeadPeopleEdition` | `UDP` | UndeadPeople(不死人)图形包-0.I适配版 | graphical | dda | 8036/16740 | 0 |  |
| 102 | `Mutant_Animals` | — | — | — | — | 14/180 | 0 | 纯贴图目录（无 modinfo） |
| 103 | `Mutant_Insects` | — | — | — | — | 11/98 | 0 | 纯贴图目录（无 modinfo） |
| 104 | `Mutation_Changes_Snofielf_Patch` | — | — | — | — | 3/12 | 0 | 纯贴图目录（无 modinfo） |
| 105 | `My_Sweet_Cataclysm` | `my_sweet_cataclysm` | My Sweet Cataclysm | misc_additions | dda | 85/124 | 0 |  |
| 106 | `Mythos-Creatures` | `Mythos-Creatures` | Mythos Mod - Mythos Creatures Only | creatures | dda | 74/0 | 0 | 附属 2; obsolete |
| 107 | `National_Guard_Camp` | — | — | — | — | 1/5 | 0 | 纯贴图目录（无 modinfo） |
| 108 | `National_Guard_Camp_KenanEdition` | — | — | — | — | 1/5 | 0 | 纯贴图目录（无 modinfo） |
| 109 | `Nechronica_Redux` | — | — | — | — | 3/22 | 0 | 纯贴图目录（无 modinfo） |
| 110 | `Nimian_Manufacture` | — | — | — | — | 3/19 | 0 | 纯贴图目录（无 modinfo） |
| 111 | `Ninja_mod` | — | — | — | — | 6/123 | 0 | 纯贴图目录（无 modinfo） |
| 112 | `No_degradation` | `No_degradation` | 取消车辆部件耐久上限 | misc_additions | dda | 137/0 | 0 |  |
| 113 | `No_degradation_GH` | `No_degradation_GH1` | 取消车辆部件耐久上限-拓展包1 | misc_additions | dda, No_degradation, blazemod | 17/0 | 0 |  |
| 114 | `No_degradation_GH2` | `No_degradation_GH2` | 取消车辆部件耐久上限-拓展包2 | misc_additions | dda, No_degradation, Cata++, secronom_lore_expansion, Arcana | 9/0 | 0 |  |
| 115 | `No_Hope` | `no_hope` | No Hope | content | dda | 745/0 | 0 |  |
| 116 | `No_NPC_Food` | `no_npc_food` | Disable NPC Needs | rebalance | dda | 0/0 | 0 | 附属 1 |
| 117 | `nocts_cata_mod` | — | — | — | — | 34/274 | 0 | 纯贴图目录（无 modinfo） |
| 118 | `nocts_cata_mod_BN` | — | — | — | — | 35/286 | 0 | 纯贴图目录（无 modinfo） |
| 119 | `nocts_cata_mod_DDA` | `Cata++` | <color_light_green>Cataclysm++</color> | content | dda | 3547/436 | 0 |  |
| 120 | `Nonperishable_Overhaul` | — | — | — | — | 14/77 | 0 | 纯贴图目录（无 modinfo） |
| 121 | `Only_Wildlife` | `Only_Wildlife` | No Monsters | monster_exclude | dda | 0/0 | 0 | 附属 1 |
| 122 | `package_bionic_professions` | `package_bionic_professions` | Bionic Professions | content | dda | 44/0 | 0 |  |
| 123 | `Perk_melee` | `perk_melee_system` | Martial Mastery | misc_additions | dda | 100/0 | 0 |  |
| 124 | `Personal_Portal_Storms` | `personal_portal_storms` | Portal Storms Ignore NPCs | rebalance | dda | 1/0 | 0 | 附属 1 |
| 125 | `PKs_Rebalancing` | — | — | — | — | 56/924 | 0 | 纯贴图目录（无 modinfo） |
| 126 | `Pneumatic_fun` | — | — | — | — | 14/69 | 0 | 纯贴图目录（无 modinfo） |
| 127 | `Project_Kawaii` | `ProjectKawaii` | 萌化计划 Lite | content | dda | 179/95 | 0 |  |
| 128 | `railroads` | `railroads` | Railroads | buildings | dda | 47/0 | 0 |  |
| 129 | `Really_Dark_Skies` | — | — | — | — | 13/165 | 0 | 纯贴图目录（无 modinfo） |
| 130 | `Reapermod_Shinigami` | — | — | — | — | 2/11 | 0 | 纯贴图目录（无 modinfo） |
| 131 | `Rummaging` | `Rummaging` | Rummaging | misc_additions | dda | 12/0 | 0 | 附属 39; obsolete |
| 132 | `rural_biome` | `ruralbiome` | Rural-Only Mapgen | content | dda | 22/0 | 0 | 附属 1; obsolete |
| 133 | `Salvaged_Robots` | — | — | — | — | 14/96 | 0 | 纯贴图目录（无 modinfo） |
| 134 | `secronom` | `secronom` | <color_light_red>Secronom</color> | content | dda | 2080/2883 | 0 |  |
| 135 | `secronom_lore_expansion` | `secronom_lore_expansion` | <color_light_red>Secronom+背景扩展</color> | content | dda, secronom | 1316/0 | 0 |  |
| 136 | `Sierra_Madre` | — | — | — | — | 4/83 | 0 | 纯贴图目录（无 modinfo） |
| 137 | `Skin_Hair_Cosmetics` | — | — | — | — | 5/16 | 0 | 纯贴图目录（无 modinfo） |
| 138 | `Sky_Island` | `skyisland` | Sky Island | total_conversion | dda | 626/0 | 0 |  |
| 139 | `Soy_Mod` | — | — | — | — | 1/1 | 0 | 纯贴图目录（无 modinfo） |
| 140 | `Standard_Combat_Tests` | `standard_combat_test` | Standard combat test suite | misc | dda | 8/0 | 0 | 附属 13 |
| 141 | `Tamable_Wildlife` | `Tamable_Wildlife` | Tamable Wildlife | rebalance | dda | 63/0 | 0 |  |
| 142 | `Tankmod_Revived` | `Tankmod_Revived` | Tankmod: Revived | vehicles | dda | 233/37 | 0 |  |
| 143 | `TEST_DATA` | `test_data` | TESTING DATA | content | dda | 629/0 | 0 | obsolete |
| 144 | `translate-dialogue` | `translate_dialogue` | Translate Complex Dialogue | accessibility | dda | 45/0 | 0 |  |
| 145 | `TropiCataclysm` | `tropicata` | TropiCataclysm | content | dda | 350/0 | 0 | 附属 3 |
| 146 | `UDP_tileADDON` | `UDP_TILE_ADDON` | UDP大地图贴图追加 | graphical | dda | 22/30 | 0 |  |
| 147 | `vamp_stuff` | `vamp_stuff` | 吸血鬼扩展 | content | dda, magiclysm | 626/173 | 0 |  |
| 148 | `Vermilion_Mod` | — | — | — | — | 1/5 | 0 | 纯贴图目录（无 modinfo） |
| 149 | `VOICEROID和NPC扩展` | `NPC_kiritan` | <color_pink>召唤 - NPC VOICEROIDs</color> | content | VOICEROID_mod | 1300/165 | 0 | 附属 1 |
| 150 | `Vorpal_Weapons` | — | — | — | — | 3/30 | 0 | 纯贴图目录（无 modinfo） |
| 151 | `Whaley_Hair_And_Tattoo` | — | — | — | — | 6/15 | 0 | 纯贴图目录（无 modinfo） |
| 152 | `Wild_Living` | — | — | — | — | 4/127 | 0 | 纯贴图目录（无 modinfo） |
| 153 | `Xedra_Evolved` | `xedra_evolved` | Xedra Evolved | content | dda | 4763/142 | 0 |  |
| 154 | `XottoCosmeticsmod` | — | — | — | — | 1/7 | 0 | 纯贴图目录（无 modinfo） |
| 155 | `Zets-Hair_Extensions_Undead` | — | — | — | — | 24/56 | 0 | 纯贴图目录（无 modinfo） |
| 156 | `Zets_CDDA_Mod` | — | — | — | — | 1/11 | 0 | 纯贴图目录（无 modinfo） |
| 157 | `Zets_Hair_Extensions` | — | — | — | — | 24/56 | 0 | 纯贴图目录（无 modinfo） |
| 158 | `ZSFixed_CDDAXP` | — | — | — | — | 12/67 | 0 | 纯贴图目录（无 modinfo） |
| 159 | `万用工具包V1.5.1` | `Omnipotent_anvil` | <color_light_green>Momoko的万用工具包</color> | items | dda | 530/26355 | 0 |  |
| 160 | `东方Mod及扩展包[0.I候选 momoko自用汉化版修复维生素报错]` | `Touhou_expansion` | 东方Project职业模组扩展包 | touhou | dda, Touhou | 3392/3 | 0 | 附属 1 |
| 161 | `丧尸位置突出显示I稳定版` | `ZB_FLASH` | 试制：丧尸位置突出显示 | accessibility | dda | 30/0 | 0 |  |
| 162 | `二刺猿载入图` | `erciyuanzhenexin` | 更多的二次元载入图 | graphical | dda | 0/14500 | 0 |  |
| 163 | `传送门抽卡MOD 0.I稳定版` | `GATCHA_Portal` | 传送门抽卡模组 | creatures | dda | 1023/3408 | 0 |  |
| 164 | `传送门抽卡对话扩展0.I稳定版` | `GATCHA_Portal_Talk` | 传送门抽卡 TALK扩展 | creatures | dda, GATCHA_Portal | 178/0 | 0 |  |
| 165 | `卡穆尔武器工坊0I稳定版 (1.53.7)` | `Murka's weapon` | 穆尔卡的<color_red>武器工坊-0I</color> | items | dda | 1119/103 | 0 |  |
| 166 | `历战` | `TemperedWeapon` | <color_red_yellow>历战模组测试版 | content | — | 29/0 | 0 |  |
| 167 | `原版优化-0.I-` | `honwaka` | <color_light_green>变更</color> - 原版优化mod | rebalance | dda | 778/0 | 0 |  |
| 168 | `召唤少女与军事0.I版Ver1.5.2` | `Summon_Animal-Girl_Military` | <color_pink>[SAM] 追加：魔物娘与军人系单位召唤道具</colo… | creatures | dda | 3248/995 | 0 |  |
| 169 | `垃圾桶` | `dimension_trashcan` | 垃圾桶 | accessibility | dda | 2/0 | 0 |  |
| 170 | `大魔法拓展V1.42[0.I版bug修复汉化]` | `Magiclysm_With_Magicitem` | <color_yellow>内容拓展 - 大魔法灾变 魔法物品</color> | content | dda, magiclysm | 492/43 | 0 |  |
| 171 | `异常气候组合包0I版` | `OLD_MIZU_SYSTEM` | 环境变化：大洪水MOD | total_conversion | dda | 117/0 | 0 | 附属 2 |
| 172 | `战斗女仆+小女仆_0.I` | `battle_maid` | 战斗女仆Redux | content | dda | 441/41 | 0 | 附属 1 |
| 173 | `拼拼侧边栏0.I稳定版1.5` | `拼拼侧边栏` | <color_yellow>拼拼侧边栏</color> | graphical | dda | 20/2899 | 0 |  |
| 174 | `挤奶扩展0.I稳定版` | `add_milking_items` | 追加模块 - 挤奶操作与牛奶原料内容新增 | items | dda | 8/0 | 0 |  |
| 175 | `无尽物品+ 0.I稳定版` | `endless_item+` | 无尽物品<color_light_green>扩充版</color> | items | dda | 45/0 | 0 |  |
| 176 | `更多CBM26年5月11日I版候选可用` | `CBM_items+` | 更多CBM | rebalance | dda | 35/0 | 0 |  |
| 177 | `最后生还者0.I稳定版` | `The_Last_of_Us` | 新增内容 - 最后生还者 | misc_additions | dda | 21/507 | 0 |  |
| 178 | `枪匠子弹大单采购_适配稳定版` | `ammo_order` | 枪匠子弹大单采购 | items | dda | 1480/0 | 0 |  |
| 179 | `枪械升级_0I版` | `GUNS_LEVEL_UP` | [GLU] 追加：可升级的枪械 | items | dda | 858/0 | 0 |  |
| 180 | `火之心1.2LastManBatttalion` | `LMB` | <color_cyan>幸存者军队</color> | content | dda | 347/1008 | 0 |  |
| 181 | `瞄准优化轻量版` | `SuperAimLite` | <color_light_green>瞄准优化Lite</color> | rebalance | dda | 3/0 | 0 |  |
| 182 | `禁止复活` | `no_reviving+` | 禁止复活 | rebalance | dda | 5/0 | 0 | 附属 34 |
| 183 | `禁用骄傲与垃圾物品` | `DDAMaid` | <color_light_green>禁用垃圾物品</color> | total_conversion | dda | 2/0 | 0 |  |
| 184 | `网购0.I稳定版` | `netshopping` | <color_yellow>¥额外内容 - 用现金网购！</color> | — | dda | 432/0 | 0 |  |
| 185 | `耐力恢复提升0.I稳定版` | `stamina_trait` | 耐力强化特性 | misc | dda | 4/0 | 0 |  |
| 186 | `耐力提高` | `提高初始耐力` | 提高初始耐力 | rebalance | dda | 0/0 | 0 | 附属 1 |
| 187 | `自动生成地下城MOD_0I版` | `TEST_RUNDUM_DANGEON_0I` | [RDD] 追加：简易自动生成地下城 | misc | dda | 230/0 | 0 |  |
| 188 | `自动贩卖机建筑_0I版` | `MORE_VENDER` | <color_green>追加：自动贩卖机站 | misc | dda | 7/0 | 0 |  |
| 189 | `花盆种植0.I稳定版` | `Uekibati_mod` | 追加 - 花盆套件 | items | dda | 110/0 | 0 |  |
| 190 | `调整-无灰尘_remove_dust_0.I` | `remove_dust` | 调整-无灰尘 | misc | dda | 8/0 | 0 |  |
| 191 | `调整-解除容器内容隐藏_NAKAMIMISERO_0.I` | `NAKAMIMISERO` | 调整-解除容器内容隐藏 | — | dda | 33/0 | 0 |  |
| 192 | `调整-防暴动建筑损毁_NO_RIOT_0.I` | `NO_RIOT` | 调整-防暴动建筑损毁 | misc | dda | 196/0 | 0 |  |
| 193 | `锈蚀黎明` | `rusty_dawn` | 锈蚀黎明 | items | dda, magiclysm | 819/54 | 0 |  |
| 194 | `马卡斯真菌0.I稳定版` | `mycus_tomodati` | 被马卡斯吸引的幸存者(非官方模组) | — | — | 125/0 | 0 |  |
| 195 | `魔物娘之夜移植版` | `MonsterGirls` | 魔物娘之夜 | content | dda | 126/0 | 0 |  |
