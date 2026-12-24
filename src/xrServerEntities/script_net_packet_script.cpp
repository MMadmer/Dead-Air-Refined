////////////////////////////////////////////////////////////////////////////
//	Module 		: script_net packet_script.cpp
//	Created 	: 06.02.2004
//  Modified 	: 24.06.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script net packet class script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "base_client_classes_wrappers.h"

namespace
{
// A script may ask for more than there is, which the game's own reading of a record never may: the answer is zero, and
// the packet is at its end.
bool packet_holds(NET_Packet& packet, u32 size)
{
    if (size <= packet.r_elapsed())
        return true;

    static u32 reported = 0;
    if (reported < 16)
    {
        ++reported;
        Msg("! A script reads %u bytes of a packet that has %u left", size, packet.r_elapsed());
        GEnv.ScriptEngine->print_stack();
    }
    packet.r_seek(packet.w_tell());
    return false;
}

template <typename T>
T read_packet(NET_Packet* packet)
{
    T value{};
    if (packet_holds(*packet, sizeof(value)))
        packet->r(&value, sizeof(value));
    return value;
}
} // namespace

void CScriptNetPacket::script_register(lua_State* luaState)
{
    using namespace luabind;
    using namespace luabind::policy;

    module(luaState)
    [
        class_<ClientID>("ClientID")
            .def(constructor<>())
            .def("value", &ClientID::value)
            .def("set", &ClientID::set)
            .def(self == other<ClientID>()),

        class_<NET_Packet>("net_packet")
            .def(constructor<>())
            .def("w_begin", &NET_Packet::w_begin)
            .def("w_tell", &NET_Packet::w_tell)
            .def("w_vec3", &NET_Packet::w_vec3)
            .def("w_float", &NET_Packet::w_float)
            .def("w_u64", &NET_Packet::w_u64)
            .def("w_s64", &NET_Packet::w_s64)
            .def("w_u32", &NET_Packet::w_u32)
            .def("w_s32", &NET_Packet::w_s32)
            .def("w_u16", &NET_Packet::w_u16)
            .def("w_s16", &NET_Packet::w_s16)
            .def("w_u8", &NET_Packet::w_u8)
            .def("w_bool", +[](NET_Packet* self, bool value)
            {
                self->w_u8(value ? 1 : 0);
            })
            .def("w_float_q16", &NET_Packet::w_float_q16)
            .def("w_float_q8", &NET_Packet::w_float_q8)
            .def("w_angle16", &NET_Packet::w_angle16)
            .def("w_angle8", &NET_Packet::w_angle8)
            .def("w_dir", &NET_Packet::w_dir)
            .def("w_sdir", &NET_Packet::w_sdir)
            .def("w_stringZ", (void (NET_Packet::*)(pcstr))(&NET_Packet::w_stringZ))
            .def("w_matrix", &NET_Packet::w_matrix)
            .def("w_clientID", &NET_Packet::w_clientID)
            .def("w_chunk_open8", &NET_Packet::w_chunk_open8, out_value<2>())
            .def("w_chunk_close8", &NET_Packet::w_chunk_close8)
            .def("w_chunk_open16", &NET_Packet::w_chunk_open16, out_value<2>())
            .def("w_chunk_close16", &NET_Packet::w_chunk_close16)
            // the time of receiving, which there is none of, then the type
            .def("r_begin", +[](NET_Packet* self, u16& type) -> u32
            {
                self->r_seek(0);
                type = read_packet<u16>(self);
                return 0;
            }, out_value<2>())
            .def("r_seek", +[](NET_Packet* self, u32 position)
            {
                self->r_seek(0);
                if (packet_holds(*self, position))
                    self->r_seek(position);
            })
            .def("r_tell", &NET_Packet::r_tell)
            // XXX: used as r_vec3(vec) -- remove pure_out_value?
            .def("r_vec3", +[](NET_Packet* self, Fvector& value)
            {
                value = packet_holds(*self, sizeof(value)) ? self->r_vec3() : Fvector{};
            }, pure_out_value<2>())
            .def("r_bool", +[](NET_Packet* self)
            {
                return read_packet<u8>(self) != 0;
            })
            .def("r_float", &read_packet<float>)
            .def("r_u64", &read_packet<u64>)
            .def("r_s64", &read_packet<s64>)
            .def("r_u32", &read_packet<u32>)
            .def("r_s32", &read_packet<s32>)
            .def("r_u16", &read_packet<u16>)
            .def("r_s16", &read_packet<s16>)
            .def("r_u8", &read_packet<u8>)
            .def("r_s8", &read_packet<s8>)
            .def("r_float_q16", +[](NET_Packet* self, float min, float max)
            {
                return packet_holds(*self, sizeof(u16)) ? self->r_float_q16(min, max) : min;
            })
            .def("r_float_q8", +[](NET_Packet* self, float min, float max)
            {
                return packet_holds(*self, sizeof(u8)) ? self->r_float_q8(min, max) : min;
            })
            // XXX: should use pure_out_value here
            .def("r_angle16", +[](NET_Packet* self, float& angle)
            {
                angle = 0.f;
                if (packet_holds(*self, sizeof(u16)))
                    self->r_angle16(angle);
            }, out_value<2>())
            .def("r_angle8", +[](NET_Packet* self, float& angle)
            {
                angle = 0.f;
                if (packet_holds(*self, sizeof(u8)))
                    self->r_angle8(angle);
            }, out_value<2>())
            .def("r_dir", +[](NET_Packet* self, Fvector& direction)
            {
                direction = {};
                if (packet_holds(*self, sizeof(u16)))
                    self->r_dir(direction);
            })
            .def("r_sdir", +[](NET_Packet* self, Fvector& vector)
            {
                vector = {};
                if (packet_holds(*self, sizeof(u16) + sizeof(float)))
                    self->r_sdir(vector);
            })
            .def("r_stringZ", +[](NET_Packet* self)
            {
                shared_str value = "";
                const u32 left = self->r_elapsed();
                if (memchr(self->B.data + self->r_tell(), 0, left) || packet_holds(*self, left + 1))
                    self->r_stringZ(value);
                return value.c_str();
            })
            .def("r_matrix", +[](NET_Packet* self, Fmatrix& matrix)
            {
                matrix.identity();
                if (packet_holds(*self, 4 * sizeof(Fvector)))
                    self->r_matrix(matrix);
            })
            .def("r_clientID", +[](NET_Packet* self)
            {
                return ClientID{ read_packet<u32>(self) };
            })
            .def("r_elapsed", &NET_Packet::r_elapsed)
            .def("r_advance", +[](NET_Packet* self, u32 size)
            {
                if (packet_holds(*self, size))
                    self->r_advance(size);
            })
            .def("r_eof", +[](NET_Packet* self)
            {
                return self->r_eof();
            })
    ];
}
