#ifndef __RETRO_MEMORY__
#define __RETRO_MEMORY__

void CheevosInit();
void CheevosExit();

extern bool bLibretroSupportsSavestateContext;

// game-transformer-harness's private interface: see GthAreaInit in retro_memory.cpp.
// The frontend copies the struct; the function stays valid while the core is loaded.
#define GTH_ENVIRONMENT_SET_AREA_INTERFACE (RETRO_ENVIRONMENT_PRIVATE | 0x4754)
#define GTH_AREA_INTERFACE_VERSION 1
struct gth_area_interface
{
	unsigned version;
	bool (*get_area)(const char *name, const void **data, size_t *size);
};

void GthAreaInit();

// game-transformer-harness's private controls: see GthControlInit in retro_memory.cpp. As above,
// the frontend copies the struct.
#define GTH_ENVIRONMENT_SET_CONTROL_INTERFACE (RETRO_ENVIRONMENT_PRIVATE | 0x4755)
#define GTH_CONTROL_INTERFACE_VERSION 1
struct gth_control_interface
{
	unsigned version;
	bool (*get_control)(const char *name, int64_t *value);
	bool (*set_control)(const char *name, int64_t value);
};

void GthControlInit();

#endif
