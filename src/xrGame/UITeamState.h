#ifndef UITEAMSTATE
#define UITEAMSTATE

#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "ui/UIXmlInit.h"

#include "game_cl_base.h"
#include "game_base.h"
#include "Level.h"

#include "xrCore/Containers/AssociativeVector.hpp"

class UITeamPanels;
class CUIFrameLineWnd;
class CUIScrollView;
class CUIXml;
class UIPlayerItem;
class UITeamHeader;

class UITeamState final : public CUIWindow
{
private:
    using inherited = CUIWindow;

    using TScrollPanel = std::pair<CUIScrollView*, UITeamHeader*>;
    using TScrollPanels = xr_vector<TScrollPanel>;

    struct TPlayerItem
    {
        UIPlayerItem* m_player_wnd;
        TScrollPanels::size_type m_panel_number;
        TPlayerItem(UIPlayerItem* player_wnd, TScrollPanels::size_type panel_number)
        {
            m_player_wnd = player_wnd;
            m_panel_number = panel_number;
        }
    };

    using MapClientIdToUIPlayer = AssociativeVector<ClientID, TPlayerItem>;

    ETeam myTeam;
    MapClientIdToUIPlayer myPlayers;

    XML_NODE teamXmlNode;
    CUIXml* mainUiXml;

    TScrollPanels m_scroll_panels;

    xr_vector<ClientID> toDeletePlayers;

    s32 m_artefact_count;

    UITeamPanels* m_teamPanels;

    UITeamState();
    bool SortingLessFunction(CUIWindow* left, CUIWindow* right);
    int InitScrollPanels();

    int m_last_panel;

    inline TScrollPanels::size_type GetNeedScrollPanelIndex();
    void ReStoreAllPlayers();
    void CleanupInternal();

public:
    UITeamState(ETeam teamId, UITeamPanels* teamPanels);
    ~UITeamState() override;

    void Init(CUIXml& uiXml, LPCSTR teamNodeName, int index);

    void AddPlayer(ClientID const& clientId);
    void RemovePlayer(ClientID const& clientId);
    bool UpdatePlayer(ClientID const& clientId);

    void SetArtefactsCount(s32 greenTeamArtC, s32 blueTeamArtC);

    s32 GetFieldValue(shared_str const& field_name) const;
    s32 GetSummaryFrags() const;

    void Update() override;
    void Draw() override;

    pcstr GetDebugType() override { return "UITeamState"; }
};

#endif
