#pragma once

#include "xrAICore/Navigation/level_graph_space.h"

namespace LevelGraph
{
class CLevelGraphManager
{
    CLevelVertex* m_nodes; // nodes array
    size_t m_vertex_count;
    bool m_compatibility_mode{};

private:
    // How many of the nodes the file holds; missing_node() stands for the rest of a file cut short.
    template <typename Node>
    static size_t nodes_there(const IReader& stream, size_t vertex_count)
    {
        const size_t there = std::min(vertex_count, size_t(stream.elapsed()) / sizeof(Node));
        if (there < vertex_count)
            Msg("! The AI map is cut short: %zu nodes of %zu", there, vertex_count);
        return there;
    }

    // A node that leads nowhere: links of zeros lead to the first node.
    static NodeCompressed missing_node()
    {
        NodeCompressed node{};
        for (u8 side = 0; side < 4; ++side)
            node.link(side, NodeCompressed::LINK_MASK);
        return node;
    }

    template <typename OldNodes>
    CLevelVertex* convert_nodes(IReader* stream, size_t vertex_count, xrAI_Versions version)
    {
        m_compatibility_mode = true;

        auto* nodes = xr_alloc<NodeCompressed>(vertex_count + 1); // additional one, so we don't trigger access violation
        const auto* oldNodes = static_cast<OldNodes*>(stream->pointer());

        const size_t there = nodes_there<OldNodes>(*stream, vertex_count);
        for (size_t i = 0; i < there; ++i)
            nodes[i] = oldNodes[i];
        std::fill(nodes + there, nodes + vertex_count, missing_node());

        // Mark end node
        // so we can spot that in debugger, if we need
        NodeCompressed& endNode = nodes[vertex_count];
        endNode.data[0]  = 'A';
        endNode.data[1]  = 'I';
        endNode.data[2]  = version;
        endNode.data[3]  = ' ';
        endNode.data[4]  = 'N';
        endNode.data[5]  = 'O';
        endNode.data[6]  = 'D';
        endNode.data[7]  = 'E';
        endNode.data[8]  = ' ';
        endNode.data[9]  = 'E';
        endNode.data[10] = 'N';
        endNode.data[11] = 'D';
        static_assert(sizeof(endNode.data) >= 12, "If you have changed the NodeCompressed structure, please update the code above.");

        static_assert(sizeof(CLevelVertex) == sizeof(NodeCompressed),
            "If you have changed the CLevelVertex class, please update the nodes allocation code above.");
        return static_cast<CLevelVertex*>(nodes);
    }

public:
    static void copy_nodes(const IReader& stream, CLevelVertex* nodes, size_t vertex_count)
    {
        const size_t there = nodes_there<CLevelVertex>(stream, vertex_count);
        std::memcpy(nodes, stream.pointer(), there * sizeof(CLevelVertex));
        for (size_t i = there; i < vertex_count; ++i)
            static_cast<NodeCompressed&>(nodes[i]) = missing_node();
    }

    // XMS: adopt an already-built heap array (base nodes + overlay appended)
    CLevelGraphManager(CLevelVertex* owned_nodes, size_t vertex_count)
        : m_nodes(owned_nodes), m_vertex_count(vertex_count), m_compatibility_mode(true)
    {
    }

    CLevelGraphManager(IReader* stream, size_t vertex_count, u32 version) : m_vertex_count(vertex_count)
    {
        switch ((xrAI_Versions)version)
        {
        case XRAI_CURRENT_VERSION:
            static_assert(XRAI_CURRENT_VERSION == XRAI_VERSION_SKYLOADER,
                "If you have changed the xrAI version, don't forget to add backward compatibility with older versions.");
            if (size_t(stream->elapsed()) / sizeof(CLevelVertex) >= vertex_count)
                m_nodes = static_cast<CLevelVertex*>(stream->pointer());
            else
            {
                m_nodes = xr_alloc<CLevelVertex>(vertex_count);
                m_compatibility_mode = true;
                copy_nodes(*stream, m_nodes, vertex_count);
            }
            break;

        case XRAI_VERSION_BORSHT_BIG:
            m_nodes = convert_nodes<NodeCompressed12>(stream, vertex_count, (xrAI_Versions)version);
            break;

        case XRAI_VERSION_BORSHT:
            m_nodes = convert_nodes<NodeCompressed11>(stream, vertex_count, (xrAI_Versions)version);
            break;

        case XRAI_VERSION_CS_COP:
            m_nodes = convert_nodes<NodeCompressed10>(stream, vertex_count, (xrAI_Versions)version);
            break;

        case XRAI_VERSION_PRIQUEL:
        case XRAI_VERSION_SOC:
            m_nodes = convert_nodes<NodeCompressed7>(stream, vertex_count, (xrAI_Versions)version);
            break;

        default:
            FATAL("Unsupported level graph version.");
            NODEFAULT;
        } // switch (version)
    }

    ~CLevelGraphManager()
    {
        if (m_compatibility_mode)
        {
            xr_free(m_nodes);
        }
    }

    [[nodiscard]] CLevelVertex* begin() { return m_nodes; }
    [[nodiscard]] CLevelVertex* end() { return m_nodes + m_vertex_count; }
};
} // namespace LevelGraph
