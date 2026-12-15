-- Preserve dungeon layouts when instance ids are packed at startup.
CREATE TABLE IF NOT EXISTS `instance_spawn_seed` (
  `instance` int(11) unsigned NOT NULL,
  `seed` int(11) unsigned NOT NULL,
  PRIMARY KEY (`instance`),
  FOREIGN KEY (`instance`) REFERENCES `instance` (`id`) ON UPDATE CASCADE ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8;
