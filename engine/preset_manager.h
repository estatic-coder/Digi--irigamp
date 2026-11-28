#ifndef PRESET_MANAGER_H
#define PRESET_MANAGER_H

#include "../dsp/dsp_types.h"

#define MAX_PRESETS 32

typedef struct {
    Preset presets[MAX_PRESETS];
    int count;
    int current_index;
} PresetManager;

void preset_manager_init(PresetManager *pm);
bool preset_manager_load_from_file(PresetManager *pm, const char *filepath);
bool preset_manager_save_to_file(PresetManager *pm, const char *filepath);
const Preset *preset_manager_get_current(const PresetManager *pm);
bool preset_manager_select(PresetManager *pm, int index);
void preset_manager_save_current(PresetManager *pm, const Preset *preset);
bool preset_manager_export_json(const Preset *p, const char *filepath);
bool preset_manager_import_json(Preset *p, const char *filepath);

#endif // PRESET_MANAGER_H
