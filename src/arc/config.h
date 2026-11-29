#ifndef NT351_ARC_CONFIG_H
#define NT351_ARC_CONFIG_H

#include <stddef.h>
#include <stdint.h>

enum arc_component_class {
    ARC_CLASS_SYSTEM = 0,
    ARC_CLASS_PROCESSOR = 1,
    ARC_CLASS_CACHE = 2,
    ARC_CLASS_ADAPTER = 3,
    ARC_CLASS_CONTROLLER = 4,
    ARC_CLASS_PERIPHERAL = 5,
    ARC_CLASS_MEMORY = 6,
};

enum arc_component_type {
    ARC_TYPE_SYSTEM = 0,
    ARC_TYPE_CPU = 1,
    ARC_TYPE_PRIMARY_ICACHE = 3,
    ARC_TYPE_PRIMARY_DCACHE = 4,
    ARC_TYPE_SCSI_ADAPTER = 10,
    ARC_TYPE_MULTIFUNCTION_ADAPTER = 12,
    ARC_TYPE_DISK_CONTROLLER = 13,
    ARC_TYPE_CDROM_CONTROLLER = 15,
    ARC_TYPE_NETWORK_CONTROLLER = 18,
    ARC_TYPE_DISPLAY_CONTROLLER = 19,
    ARC_TYPE_POINTER_CONTROLLER = 21,
    ARC_TYPE_KEYBOARD_CONTROLLER = 22,
    ARC_TYPE_DISK_PERIPHERAL = 25,
    ARC_TYPE_FLOPPY_PERIPHERAL = 26,
    ARC_TYPE_MONITOR_PERIPHERAL = 29,
    ARC_TYPE_POINTER_PERIPHERAL = 31,
    ARC_TYPE_KEYBOARD_PERIPHERAL = 32,
    ARC_TYPE_NETWORK_PERIPHERAL = 36,
    ARC_TYPE_MEMORY_UNIT = 37,
};

enum arc_component_flags {
    ARC_COMPONENT_READ_ONLY = 1u << 1,
    ARC_COMPONENT_REMOVABLE = 1u << 2,
    ARC_COMPONENT_CONSOLE_IN = 1u << 3,
    ARC_COMPONENT_CONSOLE_OUT = 1u << 4,
    ARC_COMPONENT_INPUT = 1u << 5,
    ARC_COMPONENT_OUTPUT = 1u << 6,
};

struct arc_component {
    uint32_t class_code;
    uint32_t type;
    uint32_t flags;
    uint16_t version;
    uint16_t revision;
    uint32_t key;
    uint32_t affinity_mask;
    uint32_t configuration_data_size;
    uint32_t identifier_length;
    uint32_t identifier;
};

_Static_assert(sizeof(struct arc_component) == 0x24, "ARC COMPONENT size");
_Static_assert(offsetof(struct arc_component, class_code) == 0x00, "ARC Class");
_Static_assert(offsetof(struct arc_component, type) == 0x04, "ARC Type");
_Static_assert(offsetof(struct arc_component, flags) == 0x08, "ARC Flags");
_Static_assert(offsetof(struct arc_component, version) == 0x0c, "ARC Version");
_Static_assert(offsetof(struct arc_component, revision) == 0x0e, "ARC Revision");
_Static_assert(offsetof(struct arc_component, key) == 0x10, "ARC Key");
_Static_assert(offsetof(struct arc_component, affinity_mask) == 0x14, "ARC AffinityMask");
_Static_assert(offsetof(struct arc_component, configuration_data_size) == 0x18,
               "ARC ConfigurationDataSize");
_Static_assert(offsetof(struct arc_component, identifier_length) == 0x1c,
               "ARC IdentifierLength");
_Static_assert(offsetof(struct arc_component, identifier) == 0x20, "ARC Identifier");

enum {
    ARC_CONFIG_CAPACITY = 20,
    ARC_CONFIG_IDENTIFIER_CAPACITY = 24,
    ARC_CONFIG_DATA_CAPACITY = 56,
    ARC_CONFIG_DEVICE_PATH_LIMIT = 128,
};

/* Storage owned by the firmware. Use the accessors after construction. */
struct arc_config_node {
    struct arc_component component;
    char identifier[ARC_CONFIG_IDENTIFIER_CAPACITY];
    uint8_t configuration_data[ARC_CONFIG_DATA_CAPACITY];
    uint8_t parent_index;
};

struct arc_config_tree {
    uint32_t count;
    struct arc_config_node nodes[ARC_CONFIG_CAPACITY];
};

/* tree_address is the stable 32-bit ARC virtual address of tree. */
int32_t arc_config_build_8089b(struct arc_config_tree *tree, uint32_t tree_address);
int32_t arc_config_build_qemu_8089b(struct arc_config_tree *tree, uint32_t tree_address);
int32_t arc_config_build_nt_8089b(struct arc_config_tree *tree, uint32_t tree_address,
                                  int second_disk);

const struct arc_component *arc_config_get_child(const struct arc_config_tree *tree,
                                                  const struct arc_component *current);
const struct arc_component *arc_config_get_peer(const struct arc_config_tree *tree,
                                                 const struct arc_component *current);
const struct arc_component *arc_config_get_parent(const struct arc_config_tree *tree,
                                                   const struct arc_component *current);
const struct arc_component *arc_config_get_component(const struct arc_config_tree *tree,
                                                      const char *path);
int32_t arc_config_get_data(const struct arc_config_tree *tree, void *buffer,
                            size_t capacity, const struct arc_component *component);

#endif
