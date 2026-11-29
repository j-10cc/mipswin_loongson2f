#include "arc.h"
#include "config.h"

enum {
    NO_PARENT = UINT8_MAX,
    RESOURCE_TYPE_PORT = 1,
    RESOURCE_TYPE_INTERRUPT = 2,
    RESOURCE_TYPE_DEVICE_SPECIFIC = 5,
    RESOURCE_SHARE_DEVICE_EXCLUSIVE = 1,
    RESOURCE_PORT_IO = 1,
    RESOURCE_INTERRUPT_LATCHED = 1,
    IO_FLAGS = ARC_COMPONENT_INPUT | ARC_COMPONENT_OUTPUT,
};

struct arc_partial_resource {
    uint8_t type;
    uint8_t share_disposition;
    uint16_t flags;
    uint32_t data[3];
};

struct arc_pata_resources {
    uint16_t version;
    uint16_t revision;
    uint32_t count;
    struct arc_partial_resource ports[2];
};

_Static_assert(sizeof(struct arc_partial_resource) == 0x10, "ARC resource descriptor size");
_Static_assert(offsetof(struct arc_partial_resource, data) == 0x04, "ARC resource data");
_Static_assert(offsetof(struct arc_pata_resources, ports) == 0x08, "ARC resource list header");
_Static_assert(sizeof(struct arc_pata_resources) <= ARC_CONFIG_DATA_CAPACITY,
               "ARC resource list fits tree storage");

static const struct arc_pata_resources pata_resources = {
    .version = 1,
    .revision = 2,
    .count = 2,
    .ports = {
        { RESOURCE_TYPE_PORT, RESOURCE_SHARE_DEVICE_EXCLUSIVE, RESOURCE_PORT_IO,
          {0x1f0, 0, 8} },
        { RESOURCE_TYPE_PORT, RESOURCE_SHARE_DEVICE_EXCLUSIVE, RESOURCE_PORT_IO,
          {0x3f6, 0, 1} },
    },
};

/* CM_PARTIAL_RESOURCE_LIST with a CM_KEYBOARD_DEVICE_DATA payload. */
static const struct {
    uint16_t version, revision;
    uint32_t count;
    struct arc_partial_resource descriptor;
    uint16_t data_version, data_revision;
    uint8_t type, subtype;
    uint16_t flags;
} keyboard_resources = {
    .version = 1, .revision = 2, .count = 1,
    .descriptor = { RESOURCE_TYPE_DEVICE_SPECIFIC, RESOURCE_SHARE_DEVICE_EXCLUSIVE, 0, {8, 0, 0} },
    .data_version = 1, .data_revision = 0, .type = 4,
};
_Static_assert(sizeof(keyboard_resources) == 32, "ARC keyboard resource list ABI");

struct arc_i8042_resources {
    uint16_t version, revision;
    uint32_t count;
    struct arc_partial_resource resources[3];
};
_Static_assert(sizeof(struct arc_i8042_resources) <= ARC_CONFIG_DATA_CAPACITY,
               "ARC PS/2 resource list fits tree storage");

/* The controller is on the ARC Internal bus. Its bus addresses are already
   physical and its interrupt resources carry the HAL's IRQL and vector. */
#if defined(ARC_PMON_8089B_I8042)
enum { NT_ISA_IO = 0x1fd00000, NT_ISA_IRQL = 3 };
#elif defined(QEMU_FULOONG)
enum { NT_ISA_IO = 0x1fd00000, NT_ISA_IRQL = 6 };
#else
enum { NT_ISA_IO = 0x10000000, NT_ISA_IRQL = 3 };
#endif
#define NT_I8042_RESOURCES(irq) {1, 2, 3, { \
    {RESOURCE_TYPE_PORT, RESOURCE_SHARE_DEVICE_EXCLUSIVE, 0, {NT_ISA_IO + 0x60, 0, 1}}, \
    {RESOURCE_TYPE_PORT, RESOURCE_SHARE_DEVICE_EXCLUSIVE, 0, {NT_ISA_IO + 0x64, 0, 1}}, \
    {RESOURCE_TYPE_INTERRUPT, RESOURCE_SHARE_DEVICE_EXCLUSIVE, RESOURCE_INTERRUPT_LATCHED, \
     {NT_ISA_IRQL, 32 + (irq), 1}}, \
}}
static const struct arc_i8042_resources nt_keyboard_ports = NT_I8042_RESOURCES(1);
static const struct arc_i8042_resources nt_pointer_ports = NT_I8042_RESOURCES(12);

enum profile_node_index {
    SYSTEM_NODE,
    CPU_NODE,
    MEMORY_NODE,
    MULTI_NODE,
    PATA_NODE,
    DISK_NODE,
    DISPLAY_NODE,
    MONITOR_NODE,
    KEYBOARD_CONTROLLER_NODE,
    KEYBOARD_NODE,
    POINTER_CONTROLLER_NODE,
    POINTER_NODE,
    NETWORK_CONTROLLER_NODE,
    NETWORK_NODE,
    QEMU_SCSI_NODE,
    QEMU_CDROM_NODE,
    QEMU_OPTICAL_DISK_NODE,
    NT_ICACHE_NODE = QEMU_SCSI_NODE,
    NT_DCACHE_NODE,
    NT_SECOND_DISK_NODE,
};

struct profile_node {
    uint8_t parent_index;
    uint8_t class_code;
    uint8_t type;
    uint8_t flags;
    uint32_t key;
    char identifier[ARC_CONFIG_IDENTIFIER_CAPACITY];
    const void *data;
    uint32_t data_size;
};

static const struct profile_node profile_nodes[] = {
    [SYSTEM_NODE] = { NO_PARENT, ARC_CLASS_SYSTEM, ARC_TYPE_SYSTEM,
                      0, 0, "LEMOTE-8089B", NULL, 0 },
    [CPU_NODE] = { SYSTEM_NODE, ARC_CLASS_PROCESSOR, ARC_TYPE_CPU,
                   0, 0, "", NULL, 0 },
    [MEMORY_NODE] = { SYSTEM_NODE, ARC_CLASS_MEMORY, ARC_TYPE_MEMORY_UNIT,
                      0, 0, "", NULL, 0 },
    [MULTI_NODE] = { SYSTEM_NODE, ARC_CLASS_ADAPTER, ARC_TYPE_MULTIFUNCTION_ADAPTER,
                     0, 0, "Bonito", NULL, 0 },
    [PATA_NODE] = { MULTI_NODE, ARC_CLASS_CONTROLLER, ARC_TYPE_DISK_CONTROLLER,
                     IO_FLAGS, 0, "CS5536 PATA", &pata_resources, sizeof(pata_resources) },
    [DISK_NODE] = { PATA_NODE, ARC_CLASS_PERIPHERAL, ARC_TYPE_DISK_PERIPHERAL,
                     IO_FLAGS, 0, "", NULL, 0 },
    [DISPLAY_NODE] = { MULTI_NODE, ARC_CLASS_CONTROLLER, ARC_TYPE_DISPLAY_CONTROLLER,
                        ARC_COMPONENT_OUTPUT, 0, "SM712", NULL, 0 },
    [MONITOR_NODE] = { DISPLAY_NODE, ARC_CLASS_PERIPHERAL, ARC_TYPE_MONITOR_PERIPHERAL,
                        ARC_COMPONENT_OUTPUT | ARC_COMPONENT_CONSOLE_OUT, 0, "", NULL, 0 },
    [KEYBOARD_CONTROLLER_NODE] = { MULTI_NODE, ARC_CLASS_CONTROLLER, ARC_TYPE_KEYBOARD_CONTROLLER,
                                    ARC_COMPONENT_INPUT, 0, "i8042", NULL, 0 },
    [KEYBOARD_NODE] = { KEYBOARD_CONTROLLER_NODE, ARC_CLASS_PERIPHERAL, ARC_TYPE_KEYBOARD_PERIPHERAL,
                        ARC_COMPONENT_INPUT | ARC_COMPONENT_CONSOLE_IN, 0, "", NULL, 0 },
    [POINTER_CONTROLLER_NODE] = { MULTI_NODE, ARC_CLASS_CONTROLLER, ARC_TYPE_POINTER_CONTROLLER,
                                   ARC_COMPONENT_INPUT, 0, "i8042 AUX", NULL, 0 },
    [POINTER_NODE] = { POINTER_CONTROLLER_NODE, ARC_CLASS_PERIPHERAL, ARC_TYPE_POINTER_PERIPHERAL,
                       ARC_COMPONENT_INPUT, 0, "", NULL, 0 },
    [NETWORK_CONTROLLER_NODE] = { MULTI_NODE, ARC_CLASS_CONTROLLER, ARC_TYPE_NETWORK_CONTROLLER,
                                   IO_FLAGS, 0, "RTL8139", NULL, 0 },
    [NETWORK_NODE] = { NETWORK_CONTROLLER_NODE, ARC_CLASS_PERIPHERAL, ARC_TYPE_NETWORK_PERIPHERAL,
                       IO_FLAGS, 0, "", NULL, 0 },
    [QEMU_SCSI_NODE] = { SYSTEM_NODE, ARC_CLASS_ADAPTER, ARC_TYPE_SCSI_ADAPTER,
                         0, 0, "QEMU fixture SCSI", NULL, 0 },
    [QEMU_CDROM_NODE] = { QEMU_SCSI_NODE, ARC_CLASS_CONTROLLER, ARC_TYPE_CDROM_CONTROLLER,
                          ARC_COMPONENT_INPUT, 6, "QEMU fixture CD-ROM", NULL, 0 },
    [QEMU_OPTICAL_DISK_NODE] = { QEMU_CDROM_NODE, ARC_CLASS_PERIPHERAL, ARC_TYPE_FLOPPY_PERIPHERAL,
                                 ARC_COMPONENT_INPUT | ARC_COMPONENT_READ_ONLY | ARC_COMPONENT_REMOVABLE,
                                 0, "", NULL, 0 },
};

/* 32-byte blocks, one line per refill, 64 KiB total per primary cache. */
static const uint32_t loongson_cache_key = (1u << 24) | (5u << 16) | 4u;
static const struct profile_node nt_components[] = {
    { CPU_NODE, ARC_CLASS_CACHE, ARC_TYPE_PRIMARY_ICACHE, 0, loongson_cache_key, "", NULL, 0 },
    { CPU_NODE, ARC_CLASS_CACHE, ARC_TYPE_PRIMARY_DCACHE, 0, loongson_cache_key, "", NULL, 0 },
    { PATA_NODE, ARC_CLASS_PERIPHERAL, ARC_TYPE_DISK_PERIPHERAL, IO_FLAGS, 1, "", NULL, 0 },
};
static const struct profile_node nt_keyboard = {
    KEYBOARD_CONTROLLER_NODE, ARC_CLASS_PERIPHERAL, ARC_TYPE_KEYBOARD_PERIPHERAL,
    ARC_COMPONENT_INPUT | ARC_COMPONENT_CONSOLE_IN, 0, "PCAT_ENHANCED",
    &keyboard_resources, sizeof(keyboard_resources),
};
static const struct profile_node nt_keyboard_controller = {
    MULTI_NODE, ARC_CLASS_CONTROLLER, ARC_TYPE_KEYBOARD_CONTROLLER,
    ARC_COMPONENT_INPUT, 0, "i8042", &nt_keyboard_ports, sizeof(nt_keyboard_ports),
};
static const struct profile_node nt_pointer = {
    POINTER_CONTROLLER_NODE, ARC_CLASS_PERIPHERAL, ARC_TYPE_POINTER_PERIPHERAL,
    ARC_COMPONENT_INPUT, 0, "PS2 MOUSE", NULL, 0,
};
static const struct profile_node nt_pointer_controller = {
    MULTI_NODE, ARC_CLASS_CONTROLLER, ARC_TYPE_POINTER_CONTROLLER,
    ARC_COMPONENT_INPUT, 0, "i8042 AUX", &nt_pointer_ports, sizeof(nt_pointer_ports),
};

enum { QEMU_PROFILE_COUNT = sizeof(profile_nodes) / sizeof(profile_nodes[0]) };
_Static_assert((int)QEMU_PROFILE_COUNT <= (int)ARC_CONFIG_CAPACITY, "profiles fit tree storage");

static int32_t build_tree(struct arc_config_tree *tree, uint32_t tree_address, uint32_t count,
                          const struct profile_node *extended_nodes)
{
    if (!tree || tree_address == 0 || tree_address % _Alignof(struct arc_config_tree) != 0 ||
        tree_address > UINT32_MAX - (sizeof(*tree) - 1))
        return ARC_EINVAL;

    tree->count = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const struct profile_node *profile = i < QEMU_SCSI_NODE ? &profile_nodes[i] :
            &extended_nodes[i - QEMU_SCSI_NODE];
        if (extended_nodes == nt_components) {
            if (i == KEYBOARD_CONTROLLER_NODE)
                profile = &nt_keyboard_controller;
            if (i == KEYBOARD_NODE)
                profile = &nt_keyboard;
            if (i == POINTER_CONTROLLER_NODE)
                profile = &nt_pointer_controller;
            if (i == POINTER_NODE)
                profile = &nt_pointer;
        }
        struct arc_config_node *node = &tree->nodes[i];
        uint32_t identifier_length = 0;
        uint32_t identifier_address = 0;
        uint32_t data_size = profile->data_size;
        const uint8_t *data = profile->data;

        for (size_t j = 0; j < sizeof(node->identifier); ++j)
            node->identifier[j] = profile->identifier[j];
        if (node->identifier[0] != '\0') {
            while (identifier_length < sizeof(node->identifier) &&
                   node->identifier[identifier_length] != '\0')
                ++identifier_length;
            if (identifier_length == sizeof(node->identifier))
                return ARC_EINVAL;
            ++identifier_length;
            size_t identifier_offset = offsetof(struct arc_config_tree, nodes) +
                                       i * sizeof(*node) + offsetof(struct arc_config_node, identifier);
            identifier_address = tree_address + (uint32_t)identifier_offset;
        }

        if (data_size > sizeof(node->configuration_data) || (data_size != 0 && !data))
            return ARC_EINVAL;
        for (size_t j = 0; j < sizeof(node->configuration_data); ++j)
            node->configuration_data[j] = j < data_size ? data[j] : 0;

        node->component = (struct arc_component) {
            .class_code = profile->class_code,
            .type = profile->type,
            .flags = profile->flags,
            .version = 1,
            .revision = 2,
            .key = profile->key,
            .affinity_mask = 1,
            .configuration_data_size = data_size,
            .identifier_length = identifier_length,
            .identifier = identifier_address,
        };
        node->parent_index = profile->parent_index;
    }
    for (uint32_t i = count; i < ARC_CONFIG_CAPACITY; ++i)
        tree->nodes[i].parent_index = NO_PARENT;
    tree->count = count;
    return ARC_SUCCESS;
}

int32_t arc_config_build_8089b(struct arc_config_tree *tree, uint32_t tree_address)
{
    return build_tree(tree, tree_address, QEMU_SCSI_NODE, NULL);
}

int32_t arc_config_build_qemu_8089b(struct arc_config_tree *tree, uint32_t tree_address)
{
    return build_tree(tree, tree_address, QEMU_PROFILE_COUNT, &profile_nodes[QEMU_SCSI_NODE]);
}

int32_t arc_config_build_nt_8089b(struct arc_config_tree *tree, uint32_t tree_address,
                                  int second_disk)
{
    return build_tree(tree, tree_address, NT_SECOND_DISK_NODE + (second_disk != 0), nt_components);
}

/* Storing only parent links and requiring parent < child bounds every traversal. */
static uint32_t tree_count(const struct arc_config_tree *tree)
{
    if (!tree || tree->count == 0 || tree->count > ARC_CONFIG_CAPACITY ||
        tree->nodes[0].parent_index != NO_PARENT ||
        tree->nodes[0].component.class_code != ARC_CLASS_SYSTEM ||
        tree->nodes[0].component.type != ARC_TYPE_SYSTEM)
        return 0;
    for (uint32_t i = 1; i < tree->count; ++i) {
        if (tree->nodes[i].parent_index >= i)
            return 0;
    }
    return tree->count;
}

static uint32_t component_index(const struct arc_config_tree *tree, uint32_t count,
                                const struct arc_component *component)
{
    for (uint32_t i = 0; i < count; ++i) {
        if (component == &tree->nodes[i].component)
            return i;
    }
    return count;
}

static const struct arc_component *next_with_parent(const struct arc_config_tree *tree,
                                                     uint32_t count, uint32_t start,
                                                     uint32_t parent)
{
    for (uint32_t i = start; i < count; ++i) {
        if (tree->nodes[i].parent_index == parent)
            return &tree->nodes[i].component;
    }
    return NULL;
}

const struct arc_component *arc_config_get_child(const struct arc_config_tree *tree,
                                                  const struct arc_component *current)
{
    uint32_t count = tree_count(tree);
    if (count == 0)
        return NULL;
    if (!current)
        return &tree->nodes[0].component;
    uint32_t index = component_index(tree, count, current);
    return next_with_parent(tree, count, index + 1, index);
}

const struct arc_component *arc_config_get_peer(const struct arc_config_tree *tree,
                                                 const struct arc_component *current)
{
    uint32_t count = tree_count(tree);
    uint32_t index = component_index(tree, count, current);
    if (index == count || index == 0)
        return NULL;
    return next_with_parent(tree, count, index + 1, tree->nodes[index].parent_index);
}

const struct arc_component *arc_config_get_parent(const struct arc_config_tree *tree,
                                                   const struct arc_component *current)
{
    uint32_t count = tree_count(tree);
    uint32_t index = component_index(tree, count, current);
    if (index == count || index == 0)
        return NULL;
    return &tree->nodes[tree->nodes[index].parent_index].component;
}

static const char *const path_mnemonics[] = {
    [ARC_TYPE_SCSI_ADAPTER] = "scsi",
    [ARC_TYPE_MULTIFUNCTION_ADAPTER] = "multi",
    [ARC_TYPE_DISK_CONTROLLER] = "disk",
    [ARC_TYPE_CDROM_CONTROLLER] = "cdrom",
    [ARC_TYPE_NETWORK_CONTROLLER] = "net",
    [ARC_TYPE_DISPLAY_CONTROLLER] = "video",
    [ARC_TYPE_POINTER_CONTROLLER] = "point",
    [ARC_TYPE_KEYBOARD_CONTROLLER] = "key",
    [ARC_TYPE_DISK_PERIPHERAL] = "rdisk",
    [ARC_TYPE_FLOPPY_PERIPHERAL] = "fdisk",
    [ARC_TYPE_MONITOR_PERIPHERAL] = "monitor",
    [ARC_TYPE_POINTER_PERIPHERAL] = "pointer",
    [ARC_TYPE_KEYBOARD_PERIPHERAL] = "keyboard",
    [ARC_TYPE_NETWORK_PERIPHERAL] = "network",
};

static char ascii_lower(char character)
{
    if (character >= 'A' && character <= 'Z')
        return (char)(character - 'A' + 'a');
    return character;
}

static int parse_element(const char *path, size_t *offset, size_t *name_length, uint32_t *key)
{
    const size_t limit = ARC_CONFIG_DEVICE_PATH_LIMIT;
    size_t i = *offset;
    while (i < limit && ascii_lower(path[i]) >= 'a' && ascii_lower(path[i]) <= 'z')
        ++i;
    *name_length = i - *offset;
    if (*name_length == 0 || i == limit || path[i] != '(')
        return 0;

    size_t digits_start = ++i;
    *key = 0;
    while (i < limit && path[i] >= '0' && path[i] <= '9') {
        uint32_t digit = (uint32_t)(path[i++] - '0');
        if (*key > (UINT32_MAX - digit) / 10)
            return 0;
        *key = *key * 10 + digit;
    }
    if (i == digits_start || i == limit || path[i] != ')')
        return 0;

    *offset = i + 1;
    return 1;
}

static int name_matches(const char *mnemonic, const char *name, size_t name_length)
{
    if (!mnemonic)
        return 0;
    for (size_t i = 0; i < name_length; ++i) {
        if (ascii_lower(name[i]) != mnemonic[i])
            return 0;
    }
    return mnemonic[name_length] == '\0';
}

static uint32_t matching_child(const struct arc_config_tree *tree, uint32_t count,
                               uint32_t parent, const char *name, size_t length, uint32_t key)
{
    uint32_t match = count;
    for (uint32_t i = parent + 1; i < count; ++i) {
        const struct arc_config_node *node = &tree->nodes[i];
        uint32_t type = node->component.type;
        if (node->parent_index != parent || node->component.key != key ||
            type >= sizeof(path_mnemonics) / sizeof(path_mnemonics[0]) ||
            !name_matches(path_mnemonics[type], name, length))
            continue;
        if (match != count)
            return count;
        match = i;
    }
    return match;
}

const struct arc_component *arc_config_get_component(const struct arc_config_tree *tree,
                                                      const char *path)
{
    uint32_t count = tree_count(tree);
    if (count == 0 || !path)
        return NULL;

    uint32_t index = 0;
    size_t offset = 0;
    while (offset < ARC_CONFIG_DEVICE_PATH_LIMIT) {
        const char *name = path + offset;
        size_t length;
        uint32_t key;
        if (!parse_element(path, &offset, &length, &key))
            return NULL;
        index = matching_child(tree, count, index, name, length, key);
        if (index == count)
            return NULL;
        const struct arc_component *component = &tree->nodes[index].component;
        if (component->class_code == ARC_CLASS_PERIPHERAL)
            return component;
        if (component->class_code != ARC_CLASS_ADAPTER && component->class_code != ARC_CLASS_CONTROLLER)
            return NULL;
    }
    return NULL;
}

int32_t arc_config_get_data(const struct arc_config_tree *tree, void *buffer,
                            size_t capacity, const struct arc_component *component)
{
    uint32_t count = tree_count(tree);
    uint32_t index = component_index(tree, count, component);
    if (index == count || !buffer)
        return ARC_EINVAL;

    const struct arc_config_node *node = &tree->nodes[index];
    uint32_t size = node->component.configuration_data_size;
    if (size == 0 || size > capacity || size > sizeof(node->configuration_data))
        return ARC_EINVAL;

    uint8_t *destination = buffer;
    for (uint32_t i = 0; i < size; ++i)
        destination[i] = node->configuration_data[i];
    return ARC_SUCCESS;
}
