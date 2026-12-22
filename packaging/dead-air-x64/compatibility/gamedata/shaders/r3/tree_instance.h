#pragma hlsl 2021
#ifndef TREE_INSTANCE_H
#define TREE_INSTANCE_H

// Keep in step with FTreeVisualInstanceVectorCount (FTreeVisual.h).
#define TREE_INSTANCE_VECTOR_COUNT 11
#define TREE_INSTANCE_MAX_COUNT 64

cbuffer tree_instance_data_buffer
{
    float4 tree_instance_data[TREE_INSTANCE_MAX_COUNT * TREE_INSTANCE_VECTOR_COUNT];
}

cbuffer tree_instance_control_buffer
{
    float4 tree_instance_control;
}

uint tree_instance_index(uint instance_id)
{
    return instance_id + (uint)tree_instance_control.y;
}

float3x4 tree_instance_xform(uint instance_id)
{
    uint base = tree_instance_index(instance_id) * TREE_INSTANCE_VECTOR_COUNT;
    return float3x4(tree_instance_data[base], tree_instance_data[base + 1], tree_instance_data[base + 2]);
}

float3x4 tree_instance_xform_v(uint instance_id)
{
    uint base = tree_instance_index(instance_id) * TREE_INSTANCE_VECTOR_COUNT + 3;
    return float3x4(tree_instance_data[base], tree_instance_data[base + 1], tree_instance_data[base + 2]);
}

float4 tree_instance_scale(uint instance_id)
{
    return tree_instance_data[tree_instance_index(instance_id) * TREE_INSTANCE_VECTOR_COUNT + 6];
}

float4 tree_instance_bias(uint instance_id)
{
    return tree_instance_data[tree_instance_index(instance_id) * TREE_INSTANCE_VECTOR_COUNT + 7];
}

// Row 8: xy = the static sun scale/bias, z = the tree's WIND STATE - the CPU-integrated
// damped-oscillator response of this crown (1 = following the wind exactly, above 1 while it
// overshoots after a gust, below while it lags), w = its natural-frequency factor from the
// real height of the model. The scalar path passes the same four in c_sun.
float4 tree_instance_sun(uint instance_id)
{
    return tree_instance_data[tree_instance_index(instance_id) * TREE_INSTANCE_VECTOR_COUNT + 8];
}

// Row 9: x = tree height, yz = root gust/deviation, w = validity and flexibility gate packed
// (da_tree_row_valid / da_tree_row_gate in da_tree_bend.h). The scalar path passes the same
// in c_tree; zero w keeps older producers on the analytic field with the full bend.
float4 tree_instance_tree(uint instance_id)
{
    return tree_instance_data[tree_instance_index(instance_id) * TREE_INSTANCE_VECTOR_COUNT + 9];
}

// Row 10: the tree's wind as the previous frame drew it, for the motion vectors: x = wind
// state (row 8 z), y = natural-frequency factor (row 8 w), zw = root gust/deviation (row 9 yz).
// The scalar path passes the same in c_tree_prev.
float4 tree_instance_prev(uint instance_id)
{
    return tree_instance_data[tree_instance_index(instance_id) * TREE_INSTANCE_VECTOR_COUNT + 10];
}

#endif
