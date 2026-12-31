/* Lost Islands' five achievements, as earned in GameCenterHelper.updateAchievements.
 * Each entry: id, android id (the same here), then the rest of its JSON object (already escaped). */
static const struct { const char *id, *android_id, *json; } ach_defs[] = {
    {"portal_master_i", "portal_master_i", "\"id\":\"portal_master_i\",\"title\":\"Portal Master I\",\"description\":\"Reach level 20.\",\"group\":\"Achievements\""},
    {"portal_master_ii", "portal_master_ii", "\"id\":\"portal_master_ii\",\"title\":\"Portal Master II\",\"description\":\"Reach level 40.\",\"group\":\"Achievements\""},
    {"explorer", "explorer", "\"id\":\"explorer\",\"title\":\"Explorer\",\"description\":\"Unlock every elemental island.\",\"group\":\"Achievements\""},
    {"head_in_the_clouds", "head_in_the_clouds", "\"id\":\"head_in_the_clouds\",\"title\":\"Head in the Clouds\",\"description\":\"Get a Skylander to level 15.\",\"group\":\"Achievements\""},
    {"altered_ego", "altered_ego", "\"id\":\"altered_ego\",\"title\":\"Altered Ego\",\"description\":\"Win an Alter Ego Skylander.\",\"group\":\"Achievements\""},
};
