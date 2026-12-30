-- Local z2842. Keep a rollback snapshot separate from the small runtime override table.
-- Apply offline on z2840. If interrupted, inspect the archive and schema before resuming.
CREATE TABLE creature_scale_backup_z2840 (
  Entry MEDIUMINT UNSIGNED NOT NULL PRIMARY KEY,
  Scale FLOAT NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8;
INSERT INTO creature_scale_backup_z2840 (Entry, Scale) SELECT Entry, Scale FROM creature_template;

CREATE TABLE `creature_scale_override` (
  Entry MEDIUMINT UNSIGNED NOT NULL,
  DisplayId INT UNSIGNED NOT NULL,
  Scale FLOAT NOT NULL,
  PRIMARY KEY (Entry, DisplayId)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;

-- Preserve selected rare/elite, encounter and event sizes, not the old blanket scale rules.
-- Do not carry the size to an unrelated model later assigned the same entry.
INSERT INTO creature_scale_override (Entry, DisplayId, Scale)
SELECT DISTINCT c.Entry, m.modelid, c.Scale
FROM creature_template c JOIN creature_model_info m ON m.modelid IN (c.DisplayId1,c.DisplayId2,c.DisplayId3,c.DisplayId4)
WHERE m.modelid <> 0 AND c.Scale > 0 AND c.Scale <> 1 AND c.Entry IN (
    462,1896,2476,2635,3398,3529,3531,3533,3653,4425,5226,5314,5352,5760,7874,8204,8208,9376,
    9700,10581,11661,11734,12119,12397,12475,12476,14122,14223,14228,14268,14454,14457,14464,
    14471,14472,14476,14477,14887,14888,14889,14890,14902,15082,15192,15713,15714,15715,15716,
    15747,15750,15753,15756,15757,15758,15759,15806,15808,15811,15812,15813,15814,15815,15816,
    15817,15818,16375,16604
);

ALTER TABLE creature_template DROP COLUMN `Scale`;
ALTER TABLE db_version CHANGE COLUMN required_z2840_01_mangos_mask_widen required_z2842_01_mangos_drop_creature_scale bit;
