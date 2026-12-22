// Copyright Daniel Wallin 2008. Use, modification and distribution is
// subject to the Boost Software License, Version 1.0. (See accompanying
// file LICENSE_1_0.txt or copy at http://www.boost.org/LICENSE_1_0.txt)

#define LUABIND_BUILDING

#include <luabind/class.hpp>
#include <luabind/function.hpp>
#include <luabind/detail/object.hpp>
#include <luabind/make_function.hpp>
#include <luabind/detail/conversion_policies/conversion_policies.hpp>
#include <luabind/detail/object.hpp>
#include <luabind/lua_extensions.hpp>

#include <algorithm>
#include <iterator>
#include <utility>

namespace luabind {

    bool g_allow_nil_conversion = false;

    LUABIND_API bool is_nil_conversion_allowed()
    {
	    return g_allow_nil_conversion;
    }

    LUABIND_API void allow_nil_conversion(bool allowed)
    {
	    g_allow_nil_conversion = allowed;
    }

	namespace detail {

		namespace {

			int function_destroy(lua_State* L)
			{
				function_object* fn = *(function_object**)lua_touserdata(L, 1);
				luabind_delete(fn);
				return 0;
			}

			void push_function_metatable(lua_State* L)
			{
				lua_pushstring(L, "luabind.function");
				lua_rawget(L, LUA_REGISTRYINDEX);

				if(lua_istable(L, -1))
					return;

				lua_pop(L, 1);

				lua_newtable(L);

				lua_pushstring(L, "__gc");
				lua_pushcclosure(L, &function_destroy, 0);
				lua_rawset(L, -3);

				lua_pushstring(L, "luabind.function");
				lua_pushvalue(L, -2);
				lua_rawset(L, LUA_REGISTRYINDEX);
			}

			// A pointer to this is used as a tag value to identify functions exported
			// by luabind.
			int function_tag = 0;

			// same, but for non-default functions (not from m_default_members)
			int function_tag_ndef = 0;

		} // namespace unnamed

		LUABIND_API bool is_luabind_function(lua_State* L, int index, bool allow_default /*= true*/)
		{
			// A function of luabind is a C closure: asking a Lua function for an upvalue looks its name up in the
			// debug information, and a method a script overrides is asked on every call from C++.
			if(!lua_iscfunction(L, index))
				return false;
			if(!lua_getupvalue(L, index, 2))
				return false;
			void* tag = lua_touserdata(L, -1);
			bool result = (tag == &function_tag && allow_default) || tag == &function_tag_ndef;
			lua_pop(L, 1);
			return result;
		}

		namespace
		{

			inline bool is_luabind_function(object const& obj)
			{
				obj.push(obj.interpreter());
				bool result = detail::is_luabind_function(obj.interpreter(), -1);
				lua_pop(obj.interpreter(), 1);
				return result;
			}

		} // namespace unnamed

		LUABIND_API void add_overload(
			object const& context, char const* name, object const& fn)
		{
			function_object* f = *touserdata<function_object*>(std::get<1>(getupvalue(fn, 1)));
			f->name = name;

			if(object overloads = context[name])
			{
				if(is_luabind_function(overloads) && is_luabind_function(fn))
				{
					f->next = *touserdata<function_object*>(std::get<1>(getupvalue(overloads, 1)));
					f->keepalive = overloads;
				}
			}

			context[name] = fn;
		}

		LUABIND_API object make_function_aux(lua_State* L, function_object* impl, bool default_scope /*= false*/)
		{
			void* storage = lua_newuserdata(L, sizeof(function_object*));
			push_function_metatable(L);
			*(function_object**)storage = impl;
			lua_setmetatable(L, -2);

			void* tag = default_scope ? &function_tag : &function_tag_ndef;
			lua_pushlightuserdata(L, tag);
			lua_pushcclosure(L, &function_object::entry_point, 2);
			stack_pop pop(L, 1);

			return object(from_stack(L, -1));
		}

		function_registration::~function_registration()
		{
			luabind_delete(function);
		}

		void function_registration::register_(lua_State* L, bool default_scope) const
		{
			object fn = make_function_aux(L, std::exchange(function, nullptr), default_scope);
			add_overload(object(from_stack(L, -1)), name, fn);
		}

		property_registration::~property_registration()
		{
			luabind_delete(get);
			luabind_delete(set);
		}

		void property_registration::register_(lua_State* L, bool default_scope) const
		{
			object context(from_stack(L, -1));
			object const getter = make_function_aux(L, std::exchange(get, nullptr), default_scope);
			object const setter = set ? make_function_aux(L, std::exchange(set, nullptr), default_scope) : object();

			// The property function with a third upvalue, true when the getter is a function of one overload made
			// here: such a function ignores the arguments past its own, so LuaJIT calls it with the instance and the
			// key in place of the instance's __index (luaJIT_udata_fastindex).
			getter.push(L);
			if(setter)
				setter.push(L);
			else
				lua_pushnil(L);
#ifndef XRAY_SCRIPTS_NO_BACKWARDS_COMPATIBILITY
			lua_pushboolean(L, 1);
#else
			lua_pushboolean(L, 0);
#endif
			lua_pushcclosure(L, &property_tag, 3);
			stack_pop pop(L, 1);
			context[name] = object(from_stack(L, -1));
		}

		namespace
		{
			void push_type_text(lua_State* L, type_text const& text)
			{
				luabind::string all = text.name ? luabind::string(text.name) : get_class_name(L, *text.type);
				for(unsigned left = text.decorations; left; left >>= 4)
				{
					switch(left & 15)
					{
					case type_text::pointer: all += "*"; break;
					case type_text::reference: all += "&"; break;
					case type_text::constant: all += " const"; break;
					case type_text::function: all = "function<" + all + ">"; break;
					}
				}
				lua_pushstring(L, all.c_str());
			}

			// Apart from entry_point: lua_error leaves the function that calls it, and no handler may stand around it.
			bool call_guarded(lua_State* L, function_object const& self, int& results)
			{
				invoke_context ctx(!self.next);
#ifdef XRAY_SCRIPTS_NO_BACKWARDS_COMPATIBILITY
				ctx.alone = false;
#endif
				try
				{
					results = self.call(L, ctx, lua_gettop(L));
				}
				catch(...)
				{
#ifndef LUABIND_NO_EXCEPTIONS
					handle_exception_aux(L);
#endif
					return false;
				}
#ifdef XRAY_SCRIPTS_NO_BACKWARDS_COMPATIBILITY
				if(!ctx)
				{
					ctx.format_error(L, &self);
					return false;
				}
#endif
				return true;
			}
		} // namespace unnamed

		int function_object::format_signature(lua_State* L, char const* function, bool concat) const
		{
			int const before = lua_gettop(L);
			push_type_text(L, *signature[0]);
			lua_pushstring(L, " ");
			lua_pushstring(L, function);
			lua_pushstring(L, "(");
			for(int i = 1; i < signature_size; ++i)
			{
				if(i > 1)
					lua_pushstring(L, ",");
				push_type_text(L, *signature[i]);
			}
			lua_pushstring(L, ")");
			int const parts = lua_gettop(L) - before;
			if(!concat)
				return parts;
			lua_concat(L, parts);
			return 1;
		}

		int function_object::entry_point(lua_State* L)
		{
			function_object const& self = **static_cast<function_object const**>(lua_touserdata(L, lua_upvalueindex(1)));
			int results = 0;
			if(!call_guarded(L, self, results))
				return lua_error(L);
			return results;
		}

		bool invoke_context::chosen(lua_State* L, function_object const& self, int score, int args, int& results)
		{
			if(score >= 0 && score < best_score)
			{
				best_score = score;
				candidates[0] = &self;
				candidate_index = 1;
			}
			else if(score == best_score)
			{
				if(candidate_index < int(std::size(candidates)))
					candidates[candidate_index] = &self;
				++candidate_index;
			}
			if(self.next)
				results = self.next->call(L, *this, args);
			return best_score == score && candidate_index == 1;
		}

		void invoke_context::format_error(
			lua_State* L, function_object const* overloads) const
		{
			char const* function_name =
				overloads->name.empty() ? "<unknown>" : overloads->name.c_str();

			int stacksize = lua_gettop(L);

			if(candidate_index == 0)
			{
				// Overloads
				lua_pushstring(L, "No matching overload found, candidates:\n");
				int count = 0;
				for(function_object const* f = overloads; f != 0; f = f->next)
				{
					if(count != 0)
						lua_pushstring(L, "\n");
					f->format_signature(L, function_name);
					++count;
				}
			}
			else
			{
				// Ambiguous
				lua_pushstring(L, "Ambiguous, candidates:\n");
				for(int i = 0; i < (std::min)(candidate_index, int(std::size(candidates))); ++i)
				{
					if(i != 0)
						lua_pushstring(L, "\n");
					candidates[i]->format_signature(L, function_name);
				}
			}

			// Print all passed arguments and their types
			lua_pushfstring(L, "\nPassed arguments [%d]: ", stacksize); // Args total cnt
			if (stacksize == 0)
				lua_pushstring(L, "<zero arguments>\n");
			else
			{
				for (int _index = 1; _index <= stacksize; _index++)
				{
					if (_index > 1)
						lua_pushstring(L, ", ");

					// Arg Type
					lua_pushstring(L, lua_typename(L, lua_type(L, _index)));
					// Arg Value
					lua_pushstring(L, " (");
					const char* text = lua52L_tolstring(L, _index, NULL); // automatically pushed to stack
					(void)text;
					lua_pushstring(L, ")");
				}
			lua_pushstring(L, "\n");
			}

			lua_concat(L, lua_gettop(L) - stacksize);
		}

	} // namespace detail
} // namespace luabind

