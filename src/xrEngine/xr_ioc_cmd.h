#pragma once

#define CMD0(cls)                     \
    {                                 \
        static cls x##cls();          \
        Console->AddCommand(&x##cls); \
    }
#define CMD1(cls, p1)                 \
    {                                 \
        static cls x##cls(p1);        \
        Console->AddCommand(&x##cls); \
    }
#define CMD2(cls, p1, p2)             \
    {                                 \
        static cls x##cls(p1, p2);    \
        Console->AddCommand(&x##cls); \
    }
#define CMD3(cls, p1, p2, p3)          \
    {                                  \
        static cls x##cls(p1, p2, p3); \
        Console->AddCommand(&x##cls);  \
    }
#define CMD4(cls, p1, p2, p3, p4)          \
    {                                      \
        static cls x##cls(p1, p2, p3, p4); \
        Console->AddCommand(&x##cls);      \
    }

#include "xrCore/xr_token.h"


class IConsole_Command
{
public:
    friend class CConsole;
    using TInfo = char[256];
    using TStatus = char[256];
    using vecTips = xr_vector<shared_str>;
    using vecLRU = xr_vector<shared_str>;

protected:
    pcstr cName;
    bool bEnabled;
    bool bLowerCaseArgs;
    bool bEmptyArgsHandled;

    vecLRU m_LRU;

    enum
    {
        LRU_MAX_COUNT = 10
    };

    IC bool EQ(pcstr S1, pcstr S2) { return xr_strcmp(S1, S2) == 0; }
public:
    IConsole_Command(pcstr N) : cName(N), bEnabled(true), bLowerCaseArgs(false), bEmptyArgsHandled(false)
    {
        m_LRU.reserve(LRU_MAX_COUNT + 1);
        m_LRU.clear();
    }
    virtual ~IConsole_Command()
    {
        if (Console)
            Console->RemoveCommand(this);
    }

    pcstr Name() { return cName; }
    void InvalidSyntax();
    virtual void Execute(pcstr args) = 0;
    // Asked at any time, in the main menu too: a text is always written, an empty one where there is no value.
    virtual void GetStatus(TStatus& S) { S[0] = 0; }
    virtual void Info(TInfo& I) { xr_strcpy(I, "(no arguments)"); }
    virtual void Save(IWriter* F)
    {
        TStatus S;
        GetStatus(S);
        if (S[0])
            F->w_printf("%s %s\r\n", cName, S);
    }

    virtual void fill_tips(vecTips& tips, u32 /*mode*/) { add_LRU_to_tips(tips); }
    // vecLRU& LRU () { return m_LRU; }
    virtual void add_to_LRU(shared_str const& arg);
    void add_LRU_to_tips(vecTips& tips);

}; // class IConsole_Command

// A command of older configurations that has nothing left to set: it is taken and changes nothing.
class CCC_Retired final : public IConsole_Command
{
public:
    CCC_Retired(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override {}
    void Info(TInfo& I) override { xr_strcpy(I, "has no effect"); }
    void Save(IWriter*) override {}
};

class CCC_Mask : public IConsole_Command
{
protected:
    Flags32* value;
    u32 mask;

public:
    CCC_Mask(pcstr N, Flags32* V, u32 M) : IConsole_Command(N), value(V), mask(M){};
    bool GetValue() const { return value->test(mask); }
    void Execute(pcstr args) override
    {
        if (EQ(args, "on"))
            value->set(mask, true);
        else if (EQ(args, "off"))
            value->set(mask, false);
        else if (EQ(args, "1"))
            value->set(mask, true);
        else if (EQ(args, "0"))
            value->set(mask, false);
        else
            InvalidSyntax();
    }
    void GetStatus(TStatus& S) override { xr_strcpy(S, value->test(mask) ? "on" : "off"); }
    void Info(TInfo& I) override { xr_strcpy(I, "'on/off' or '1/0'"); }
    void fill_tips(vecTips& tips, u32 /*mode*/) override
    {
        TStatus str;
        xr_sprintf(str, sizeof(str), "%s (current) [on/off]", value->test(mask) ? "on" : "off");
        tips.push_back(str);
    }
};

class CCC_ToggleMask : public IConsole_Command
{
protected:
    Flags32* value;
    u32 mask;

public:
    CCC_ToggleMask(pcstr N, Flags32* V, u32 M) : IConsole_Command(N), value(V), mask(M) { bEmptyArgsHandled = true; }
    bool GetValue() const { return value->test(mask); }
    void Execute(pcstr /*args*/) override
    {
        value->set(mask, !GetValue());
        TStatus S;
        strconcat(sizeof(S), S, cName, " is ", value->test(mask) ? "on" : "off");
        Log(S);
    }
    void GetStatus(TStatus& S) override { xr_strcpy(S, value->test(mask) ? "on" : "off"); }
    void Info(TInfo& I) override { xr_strcpy(I, "'on/off' or '1/0'"); }
    void fill_tips(vecTips& tips, u32 /*mode*/) override
    {
        TStatus str;
        xr_sprintf(str, sizeof(str), "%s (current) [on/off]", value->test(mask) ? "on" : "off");
        tips.push_back(str);
    }
};

class CCC_Token : public IConsole_Command
{
protected:
    u32* value;
    const xr_token* tokens;

public:
    CCC_Token(pcstr N, u32* V, const xr_token* T) : IConsole_Command(N), value(V), tokens(T){}

    void Execute(pcstr args) override
    {
        const xr_token* tok = GetToken();
        if (!tok)
        {
            Msg("! token [%s] is null", cName);
            return;
        }
        while (tok->name)
        {
            if (xr_stricmp(tok->name, args) == 0)
            {
                *value = tok->id;
                break;
            }
            tok++;
        }
        if (!tok->name)
            InvalidSyntax();
    }
    void GetStatus(TStatus& S) override
    {
        const xr_token* tok = GetToken();
        while (tok->name)
        {
            if (tok->id == (int)GetValue())
            {
                xr_strcpy(S, tok->name);
                return;
            }
            tok++;
        }
        xr_strcpy(S, "?");
        return;
    }
    void Info(TInfo& I) override
    {
        auto available_size = (std::intptr_t)std::size(I) - 1;

        I[0] = 0;
        const xr_token* tok = GetToken();
        while (tok->name)
        {
            if (I[0])
                xr_strcat(I, "/");

            const auto name_size = (std::intptr_t)xr_strlen(tok->name);
            if (name_size > available_size)
            {
                if (available_size >= 3)
                    xr_strcat(I, "...");
                break; // don't just crash there, come in
            }

            xr_strcat(I, tok->name);
            available_size -= name_size;
            tok++;
        }
    }
    virtual const xr_token* GetToken() noexcept { return tokens; }
    [[nodiscard]] virtual u32 GetValue() const noexcept { return *value; }
    void fill_tips(vecTips& tips, u32 /*mode*/) override
    {
        TStatus str;
        bool res = false;
        const xr_token* tok = GetToken();
        while (tok->name && !res)
        {
            if (tok->id == (int)GetValue())
            {
                xr_sprintf(str, sizeof(str), "%s (current)", tok->name);
                tips.push_back(str);
                res = true;
            }
            tok++;
        }
        if (!res)
        {
            tips.push_back("--- (current)");
        }
        tok = GetToken();
        while (tok->name)
        {
            tips.push_back(tok->name);
            tok++;
        }
    }
};

// A choice of older configurations that has one value left: every word it knew is taken and changes nothing, a menu's
// list offers the one that stands.
class CCC_RetiredToken final : public CCC_Token
{
    const xr_token* m_known;
    xr_token m_choice[2]{};
    u32 m_value;

public:
    CCC_RetiredToken(pcstr name, const xr_token* known, u32 value) : CCC_Token(name, &m_value, m_choice), m_known(known), m_value(value)
    {
        while (u32(known->id) != value)
            ++known;
        m_choice[0] = *known;
    }
    void Execute(pcstr args) override
    {
        for (const xr_token* token = m_known; token->name; ++token)
        {
            if (!xr_stricmp(token->name, args))
                return;
        }
        InvalidSyntax();
    }
    void Info(TInfo& I) override { xr_strcpy(I, "has no effect"); }
    void Save(IWriter*) override {}
};

class CCC_Float : public IConsole_Command
{
protected:
    float* value;
    float min, max;

public:
    CCC_Float(pcstr N, float* V, float _min = 0, float _max = 1)
        : IConsole_Command(N), value(V), min(_min), max(_max){}
    float GetValue() const { return *value; }
    void GetBounds(float& fmin, float& fmax) const
    {
        fmin = min;
        fmax = max;
    }

    void Execute(pcstr args) override
    {
        float v = float(atof(args));
        if (v < (min - EPS) || v > (max + EPS))
            InvalidSyntax();
        else
            *value = v;
    }
    void GetStatus(TStatus& S) override
    {
        xr_sprintf(S, sizeof(S), "%3.5f", *value);
        while (xr_strlen(S) && ('0' == S[xr_strlen(S) - 1]))
            S[xr_strlen(S) - 1] = 0;
    }
    void Info(TInfo& I) override { xr_sprintf(I, sizeof(I), "float value in range [%3.3f,%3.3f]", min, max); }
    void fill_tips(vecTips& tips, u32 mode) override
    {
        TStatus str;
        xr_sprintf(str, sizeof(str), "%3.5f (current) [%3.3f,%3.3f]", *value, min, max);
        tips.push_back(str);
        IConsole_Command::fill_tips(tips, mode);
    }
};

class CCC_Vector3 : public IConsole_Command
{
protected:
    Fvector* value;
    Fvector min, max;

public:
    CCC_Vector3(pcstr N, Fvector* V, const Fvector _min, const Fvector _max) : IConsole_Command(N), value(V)
    {
        min.set(_min);
        max.set(_max);
    };
    const Fvector GetValue() const { return *GetValuePtr(); }
    // Asked anew every time: what holds the value may come and go.
    virtual Fvector* GetValuePtr() const { return value; }
    void Execute(pcstr args) override
    {
        Fvector v;
        if (3 != scan(args, v.x, ',', v.y, ',', v.z))
        {
            if (3 != scan(args, '(', v.x, ',', v.y, ',', v.z, ')'))
            {
                InvalidSyntax();
                return;
            }
        }
        if (v.x < min.x || v.y < min.y || v.z < min.z)
        {
            InvalidSyntax();
            return;
        }
        if (v.x > max.x || v.y > max.y || v.z > max.z)
        {
            InvalidSyntax();
            return;
        }
        GetValuePtr()->set(v);
    }
    void GetStatus(TStatus& S) override
    {
        const Fvector v = GetValue();
        xr_sprintf(S, sizeof(S), "(%f, %f, %f)", v.x, v.y, v.z);
    }
    void Info(TInfo& I) override
    {
        xr_sprintf(I, sizeof(I), "vector3 in range [%e,%e,%e]-[%e,%e,%e]", min.x, min.y, min.z, max.x, max.y, max.z);
    }
    void fill_tips(vecTips& tips, u32 mode) override
    {
        const Fvector v = GetValue();
        TStatus str;
        xr_sprintf(str, sizeof(str), "(%e, %e, %e) (current) [(%e,%e,%e)-(%e,%e,%e)]", v.x, v.y, v.z, min.x, min.y,
            min.z, max.x, max.y, max.z);
        tips.push_back(str);
        IConsole_Command::fill_tips(tips, mode);
    }
};

class CCC_Vector4 : public IConsole_Command
{
protected:
    Fvector4* value;
    Fvector4 min, max;

public:
    CCC_Vector4(pcstr name, Fvector4* val, const Fvector4 _min, const Fvector4 _max)
        : IConsole_Command(name), value(val), min(_min), max(_max) {}

    [[nodiscard]]
    Fvector4 GetValue() const { return *value; }

    [[nodiscard]]
    Fvector4* GetValuePtr() const { return value; }

    void Execute(pcstr args) override
    {
        Fvector4 v;
        if (4 != scan(args, v.x, ',', v.y, ',', v.z, ',', v.w))
        {
            if (4 != scan(args, '(', v.x, ',', v.y, ',', v.z, ',', v.w, ')'))
            {
                InvalidSyntax();
                return;
            }
        }

        if (v.x < min.x || v.y < min.y || v.z < min.z || v.w < min.w)
        {
            InvalidSyntax();
            return;
        }
        if (v.x > max.x || v.y > max.y || v.z > max.z || v.w > max.w)
        {
            InvalidSyntax();
            return;
        }
        value->set(v);
    }

    void GetStatus(TStatus& S) override
    {
        xr_sprintf(S, "(%f, %f, %f, %f)", value->x, value->y, value->z, value->w);
    }

    void Info(TInfo& I) override
    {
        xr_sprintf(I, "vector4 in range [%e,%e,%e,%e]-[%e,%e,%e,%e]", min.x, min.y, min.z, min.w, max.x,
            max.y, max.z, max.w);
    }

    void fill_tips(vecTips& tips, u32 mode) override
    {
        TStatus str;
        xr_sprintf(str, "(%e, %e, %e, %e) (current) [(%e,%e,%e,%e)-(%e,%e,%e,%e)]",
            value->x, value->y, value->z, value->w,
            min.x, min.y, min.z, min.w, max.x, max.y, max.z, max.w);
        tips.emplace_back(str);
        IConsole_Command::fill_tips(tips, mode);
    }
};

class CCC_Integer : public IConsole_Command
{
protected:
    int* value;
    int min, max;

public:
    [[nodiscard]] virtual int GetValue() const { return *value; }
    void GetBounds(int& imin, int& imax) const
    {
        imin = min;
        imax = max;
    }

    CCC_Integer(pcstr N, int* V, int _min = 0, int _max = 999) : IConsole_Command(N), value(V), min(_min), max(_max){}

    void Execute(pcstr args) override
    {
        int v = atoi(args);
        if (v < min || v > max)
            InvalidSyntax();
        else
            *value = v;
    }
    void GetStatus(TStatus& S) override { xr_itoa(GetValue(), S, 10); }
    void Info(TInfo& I) override { xr_sprintf(I, sizeof(I), "integer value in range [%d,%d]", min, max); }
    void fill_tips(vecTips& tips, u32 mode) override
    {
        TStatus str;
        xr_sprintf(str, sizeof(str), "%d (current) [%d,%d]", GetValue(), min, max);
        tips.push_back(str);
        IConsole_Command::fill_tips(tips, mode);
    }
};

// A number of older configurations that nothing reads: it is taken and kept within its bounds, for the sliders of mods
// that stand over it, and is not saved.
template <class Command, typename Number>
class CCC_RetiredNumber final : public Command
{
    Number m_value;

public:
    CCC_RetiredNumber(pcstr name, Number value, Number min, Number max) : Command(name, &m_value, min, max), m_value(value) {}
    void Info(IConsole_Command::TInfo& I) override { xr_strcpy(I, "has no effect"); }
    void Save(IWriter*) override {}
};
using CCC_RetiredFloat = CCC_RetiredNumber<CCC_Float, float>;
using CCC_RetiredInteger = CCC_RetiredNumber<CCC_Integer, int>;

// A setting another owner gives - a preset, the look, the code: the console changes it for the session, and a line of user.ltx
// never stands against the owner.
class CCC_RuntimeInteger final : public CCC_Integer
{
public:
    using CCC_Integer::CCC_Integer;
    void Save(IWriter*) override {}
};

class CCC_RuntimeFloat final : public CCC_Float
{
public:
    using CCC_Float::CCC_Float;
    void Save(IWriter*) override {}
};

class CCC_RuntimeToken final : public CCC_Token
{
public:
    using CCC_Token::CCC_Token;
    void Save(IWriter*) override {}
};

// A second name of a setting: it reads and changes the same value, and the setting is saved under its first name alone.
template <typename Command>
class CCC_Alias final : public Command
{
public:
    using Command::Command;
    void Save(IWriter*) override {}
};
using CCC_MaskAlias = CCC_Alias<CCC_Mask>;
using CCC_FloatAlias = CCC_Alias<CCC_Float>;

class CCC_String : public IConsole_Command
{
protected:
    pstr value;
    int size;

public:
    CCC_String(pcstr N, pstr V, int _size = 2) : IConsole_Command(N), value(V), size(_size)
    {
        bLowerCaseArgs = false;
        R_ASSERT(V);
        R_ASSERT(size > 1);
    };

    void Execute(pcstr args) override { xr_strncpy(value, size, args, size - 1); }
    void GetStatus(TStatus& S) override { xr_strcpy(S, value); }
    void Info(TInfo& I) override { xr_sprintf(I, sizeof(I), "string with up to %d characters", size); }
    void fill_tips(vecTips& tips, u32 mode) override
    {
        tips.push_back((pcstr)value);
        IConsole_Command::fill_tips(tips, mode);
    }
};

class CCC_LoadCFG : public IConsole_Command
{
public:
    virtual bool allow(pcstr /*cmd*/) { return true; }
    CCC_LoadCFG(pcstr N);
    static bool Loading(); // a config file is being read
    void Execute(pcstr args) override;
};
