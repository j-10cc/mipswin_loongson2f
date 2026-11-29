/* Frozen ARC builder plus explicit CPU-physical Internal-bus SM712 resources. */
#define arc_config_build_nt_8089b arc_config_build_nt_before_sm712
#include "config.c"
#undef arc_config_build_nt_8089b
int32_t arc_config_build_nt_8089b(struct arc_config_tree *tree,uint32_t address,int second)
{
    int32_t status=arc_config_build_nt_before_sm712(tree,address,second);
    if(status) return status;
    static const struct {
        uint16_t version,revision; uint32_t count;
        struct arc_partial_resource ranges[3];
    } resources={1,2,3,{
        {3,1,0,{0x14000000,0,1024*600*2}},
        {3,1,0,{0x1440c000,0,0x44}},
        {3,1,0,{0x1fd003c4,0,2}},
    }};
    _Static_assert(sizeof(resources)==ARC_CONFIG_DATA_CAPACITY,"SM712 ARC resource size");
    struct arc_config_node *node=&tree->nodes[DISPLAY_NODE];
    const uint8_t *src=(const uint8_t *)&resources;
    for(size_t i=0;i<sizeof(resources);i++) node->configuration_data[i]=src[i];
    node->component.configuration_data_size=sizeof(resources);
    return status;
}
