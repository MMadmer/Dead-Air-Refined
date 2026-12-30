// Who somebody is: his picture, name, rank, faction, fame and attitude to the player. Asks ui::person() by his number.
#pragma once

#include "xrInterface/Model/Person.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIStatic;
class CUIXml;
class CUIScrollView;

class CUICharacterInfo final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    enum UIItemType
    {
        eIcon = 0,
        eIconOver,
        eRankIcon,
        eRankIconOver,
        eCommunityIcon,
        eCommunityIconOver,
        eCommunityBigIcon,
        eCommunityBigIconOver,

        eName,
        eNameCaption,
        eRole,
        eRank,
        eRankCaption,
        eCommunity,
        eCommunityCaption,
        eReputation,
        eReputationCaption,
        eRelation,
        eRelationCaption,

        eMaxCaption
    };

private:
    ui::PersonView m_person;
    CUIStatic* m_icons[eMaxCaption]{};
    CUIScrollView* pUIBio{};
    u32 m_original_color{0xFFFFFFFF};
    u32 m_deadbody_color{};
    u32 m_asked_at{};
    bool m_shown{};

    void Create(CUIXml& xml, pcstr node, UIItemType type);
    void Write(UIItemType type, const shared_str& words);
    void ShowPart(UIItemType type, bool shown);
    // `anew`: everything of him, or what has become another.
    void ShowPerson(const ui::PersonView& person, bool anew);

public:
    CUICharacterInfo() : CUIWindow(CUICharacterInfo::GetDebugType()) {}

    void InitCharacterInfo(Fvector2 pos, Fvector2 size, CUIXml* xml_doc);
    void InitCharacterInfo(Fvector2 pos, Fvector2 size, cpcstr xml_name, cpcstr xml_name2 = nullptr);
    void InitCharacterInfo(CUIXml* xml_doc, LPCSTR node_str);

    void InitCharacter(u16 id);
    void ClearInfo();

    void Update() override;

    u16 OwnerID() const { return m_person.id; }
    [[nodiscard]] const ui::PersonView& Person() const { return m_person; }

    CUIStatic& UIIcon() const { return Part(eIcon); }
    CUIStatic& UIName() const { return Part(eName); }
    CUIStatic& UICommunity() const { return Part(eCommunity); }
    CUIStatic& UICommunityCaption() const { return Part(eCommunityCaption); }
    // None: the layout has no such part.
    CUIStatic* GetIcon(UIItemType icon) const { return m_icons[icon]; }

    const shared_str& IconName() const { return m_person.portrait; }

    pcstr GetDebugType() override { return "CUICharacterInfo"; }

private:
    CUIStatic& Part(UIItemType type) const
    {
        VERIFY(m_icons[type]);
        return *m_icons[type];
    }
};
