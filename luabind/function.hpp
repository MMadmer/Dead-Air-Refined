// Copyright Daniel Wallin 2008. Use, modification and distribution is
// subject to the Boost Software License, Version 1.0. (See accompanying
// file LICENSE_1_0.txt or copy at http://www.boost.org/LICENSE_1_0.txt)

#ifndef LUABIND_FUNCTION2_081014_HPP
# define LUABIND_FUNCTION2_081014_HPP

# include <luabind/make_function.hpp>
# include <luabind/scope.hpp>
# include <luabind/detail/call_function.hpp>

namespace luabind {

	namespace detail
	{

		// A function under its name, made where it is defined and given to Lua when its scope is registered.
		struct LUABIND_API function_registration : registration
		{
			function_registration(char const* name, function_object* function)
				: name(name), function(function)
			{}
			~function_registration();

			void register_(lua_State* L, bool default_scope = false) const override;

		private:
			char const* name;
			mutable function_object* function;
		};

		LUABIND_API bool is_luabind_function(lua_State* L, int index, bool allow_default = true);

	} // namespace detail

	template <class F, typename... PolicyInjectors>
	scope def(char const* name, F f, policy_list<PolicyInjectors...> const&)
	{
		return scope(luabind::unique_ptr<detail::registration>(
			luabind_new<detail::function_registration>(name,
				detail::new_function(f, deduce_signature_t<F>(), policy_list<PolicyInjectors...>()))));
	}

	template <class F>
	scope def(char const* name, F f)
	{
		return def(name, f, no_policies());
	}

} // namespace luabind

#endif // LUABIND_FUNCTION2_081014_HPP

