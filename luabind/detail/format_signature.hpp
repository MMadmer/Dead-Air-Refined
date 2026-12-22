// Copyright Daniel Wallin 2008. Use, modification and distribution is
// subject to the Boost Software License, Version 1.0. (See accompanying
// file LICENSE_1_0.txt or copy at http://www.boost.org/LICENSE_1_0.txt)

#ifndef LUABIND_FORMAT_SIGNATURE_081014_HPP
# define LUABIND_FORMAT_SIGNATURE_081014_HPP

#include <luabind/config.hpp>
#include <luabind/lua_include.hpp>
#include <luabind/typeid.hpp>
#include <luabind/detail/meta.hpp>

namespace luabind {
	namespace adl {

		class object;
		class argument;
		template <class Base>
		struct table;

	} // namespace adl

	using adl::object;
	using adl::argument;
	using adl::table;

	namespace detail {

		LUABIND_API luabind::string get_class_name(lua_State* L, type_id const& i);

		// A type in a signature's text: the type without its pointers, references and consts, and those, a hexadecimal
		// digit each, from the inside out. A signature is a table of these: the text is put together when it is asked
		// for, by one function for every signature.
		struct type_text
		{
			enum decoration : unsigned { pointer = 1, reference, constant, function };

			std::type_info const* type; // null: the name says it
			char const* name;
			unsigned decorations;

			constexpr type_text decorated(decoration add) const
			{
				unsigned at = 0;
				while (decorations >> at)
					at += 4;
				return { type, name, decorations | unsigned(add) << at };
			}
		};

		template <class T>
		struct type_text_of
		{
			static constexpr type_text value{ &typeid(T), nullptr, 0 };
		};

		template <class T>
		struct type_text_of<T*>
		{
			static constexpr type_text value = type_text_of<T>::value.decorated(type_text::pointer);
		};

		template <class T>
		struct type_text_of<T&>
		{
			static constexpr type_text value = type_text_of<T>::value.decorated(type_text::reference);
		};

		template <class T>
		struct type_text_of<T const>
		{
			static constexpr type_text value = type_text_of<T>::value.decorated(type_text::constant);
		};

		template <class Base>
		struct type_text_of<table<Base>>
		{
			static constexpr type_text value{ nullptr, "table", 0 };
		};

# define LUABIND_TYPE_TEXT(x) \
		template <> \
		struct type_text_of<x> \
		{ \
			static constexpr type_text value{ nullptr, #x, 0 }; \
		};

# define LUABIND_INTEGRAL_TYPE_TEXT(x) \
		LUABIND_TYPE_TEXT(x) \
		LUABIND_TYPE_TEXT(unsigned x)

		LUABIND_INTEGRAL_TYPE_TEXT(char)
		LUABIND_INTEGRAL_TYPE_TEXT(short)
		LUABIND_INTEGRAL_TYPE_TEXT(int)
		LUABIND_INTEGRAL_TYPE_TEXT(long)

		LUABIND_TYPE_TEXT(void)
		LUABIND_TYPE_TEXT(bool)
		LUABIND_TYPE_TEXT(luabind::string)
		LUABIND_TYPE_TEXT(lua_State)

		LUABIND_TYPE_TEXT(luabind::object)
		LUABIND_TYPE_TEXT(luabind::argument)

# undef LUABIND_INTEGRAL_TYPE_TEXT
# undef LUABIND_TYPE_TEXT

		template <class Signature>
		struct signature_text;

		// The result, then the arguments.
		template <class... Types>
		struct signature_text<meta::type_list<Types...>>
		{
			static constexpr type_text const* types[] = { &type_text_of<Types>::value... };
		};

	} // namespace detail

} // namespace luabind

#endif // LUABIND_FORMAT_SIGNATURE_081014_HPP

