// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/TalkSource.h"

#include "alife/game_news.h"
#include "base/character_definitions.h"
#include "base/date_time.h"
#include "interface/GameUI.h"
#include "interface/sources/Sources.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "item/InventoryOwner.h"
#include "level/Actor_Flags.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/dialog_definitions.h"
#include "player/Actor.h"
#include "player/PhraseDialogManager.h"
#include "xrCore/Tuning.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/ObjectRef.h"
#include "xrLocalization/StringTable.h"
#include "xrInterface/Model/Talk.h"
#include "xrInterface/Model/Workshop.h"
#include "xrInterface/Views/Talk/UITalkWnd.h"

#include <cstring>
#include <memory>

// dar_talk_player_name: whether the player's words go under the name of his character.
int g_dar_talk_player_name = 1;

namespace
{
struct TalkWindow
{
    float mouth_height, look_height, turn_slack, farthest_aside;
    Fvector2 turn_speed;
    void Read(const Tuning::Section& in)
    {
        in(mouth_height, "mouth_height");
        in(look_height, "look_height");
        in(turn_slack, "turn_slack");
        in(turn_speed, "turn_speed");
        in(farthest_aside, "farthest_aside", 0.1f);
    }
};
const Tuning::Table<TalkWindow> g_talk{"engine_talk_window"};

// The player's talk with his partner, from the opening of its window to its closing.
class Conversation
{
public:
    void Begin();
    void End();
    void Frame();

    void Say(const shared_str& reply);
    void Trade();
    void Repair() { Cover(&CGameUI::StartUpgrade); }
    void AskAgain() { m_ask_again = true; }

    void Hear(const shared_str& text, pcstr speaker);
    void Hand(ui::TalkLine&& line);
    bool Hears(const CInventoryOwner& speaker) const { return m_partner == &speaker && m_voice._feedback(); }

private:
    bool Goes() const { return m_actor && m_partner; }
    void Greet();
    void PartnerGone(IGameObject*);
    void Leave();
    void Cover(void (CGameUI::*open)(CInventoryOwner*, CInventoryOwner*));

    void SayPhrase(shared_str phrase);
    void ListReplies();
    void Add(const shared_str& text, pcstr speaker, bool mine);
    void Put(ui::TalkLine&& line);

    void Voice(pcstr text);
    void Silence();
    Fvector Mouth() const;
    void TurnToPartner();

    ObjectRef<CActor> m_actor;
    // The partner may be released in the middle of the talk (a script, an offline switch).
    ObjectWatch m_partner_watch;
    CInventoryOwner* m_partner{};
    CPhraseDialogManager* m_partner_talk{};

    DIALOG_SHARED_PTR m_dialog; // none: the player chooses what to speak of
    ref_sound m_voice;
    xr_vector<ui::TalkLine> m_lines;
    u32 m_number{};
    bool m_ask_again{};
};

std::unique_ptr<Conversation> conversation;

void Conversation::Begin()
{
    m_actor = Actor();
    if (m_actor && m_actor->IsTalking())
        Greet();
    InventoryUtilities::SendInfoToLuaScripts("ui_talk_show");
}

void Conversation::Greet()
{
    m_partner = m_actor->GetTalkPartner();
    m_partner_talk = smart_cast<CPhraseDialogManager*>(m_partner);
    if (!m_partner || !m_partner_talk)
    {
        m_partner = nullptr;
        return;
    }
    m_partner_watch.set(m_partner->cast_game_object(), MakeDelegate<&Conversation::PartnerGone>(this));

    ui::Talk& talk = ui::talk();
    talk.partner = m_partner->object_id();
    talk.player = m_actor->ID();
    talk.voice = m_partner->NeedOsoznanieMode();
    talk.covered = false;

    m_partner_talk->UpdateAvailableDialogs(m_actor);
    if (!m_partner_talk->AvailableDialogs().empty())
    {
        m_dialog = m_partner_talk->AvailableDialogs().front();
        m_partner_talk->InitDialog(m_actor, m_dialog);
        Add(m_dialog->GetPhraseText("0"), m_partner->Name(), false);
        m_partner_talk->SayPhrase(m_dialog, "0");
        if (m_dialog && m_dialog->IsFinished())
            m_dialog = nullptr;
    }
    ListReplies();
    if (!Goes())
        return;
    TurnToPartner();
    InventoryUtilities::SendInfoToActor("ui_talk_show");
}

void Conversation::End()
{
    Silence();
    InventoryUtilities::SendInfoToActor("ui_talk_hide");
    InventoryUtilities::SendInfoToLuaScripts("ui_talk_hide");

    m_dialog = nullptr;
    if (m_actor && m_actor->IsTalking())
        m_actor->StopTalk();
    m_actor = nullptr;
    m_partner_watch.clear();
    m_partner = nullptr;
    m_partner_talk = nullptr;
    m_ask_again = false;
    m_lines.clear();

    ui::Talk& talk = ui::talk();
    talk.history.Clear();
    talk.replies.Clear();
    talk.covered = false;
}

void Conversation::PartnerGone(IGameObject*)
{
    Leave();
    // The window that is only being opened now cannot close: it does so in its first frame, without him.
    m_partner = nullptr;
    m_partner_talk = nullptr;
    m_dialog = nullptr;
}

void Conversation::Leave()
{
    if (CGameUI* const game_ui = CurrentGameUI())
        game_ui->TalkMenu->HideDialog();
}

void Conversation::Frame()
{
    if (!Goes() || !m_actor->IsTalking())
    {
        Leave();
        return;
    }

    ui::Talk& talk = ui::talk();
    CGameUI* const game_ui = CurrentGameUI();
    if (talk.covered && game_ui && game_ui->TopInputReceiver() == game_ui->TalkMenu)
    {
        talk.covered = false;
        InventoryUtilities::SendInfoToActor("ui_talk_show");
    }
    if (m_ask_again)
        ListReplies();
    if (!Goes())
        return;

    TurnToPartner();
    talk.door = talk.voice                  ? ui::TalkDoor::None :
        m_partner->Character().mechanic     ? ui::TalkDoor::Repair :
        m_partner->IsTradeEnabled()         ? ui::TalkDoor::Trade :
                                              ui::TalkDoor::None;
    if (m_voice._feedback())
        m_voice.set_position(Mouth());
}

void Conversation::Say(const shared_str& reply)
{
    // The second click on a reply that is answered already.
    if (m_ask_again || !Goes())
        return;

    shared_str phrase = reply;
    if (!m_dialog)
    {
        m_dialog = m_actor->GetDialogByID(reply);
        if (m_dialog)
            m_actor->InitDialog(m_partner_talk, m_dialog);
        phrase = "0";
    }
    if (m_dialog)
        SayPhrase(phrase);
    m_ask_again = true;
}

void Conversation::SayPhrase(shared_str phrase)
{
    const shared_str nameless = StringTable().translate("st_actor_generic_name");
    Add(m_dialog->GetPhraseText(phrase), g_dar_talk_player_name ? m_actor->Name() : nameless.c_str(), true);
    m_actor->SayPhrase(m_dialog, phrase);
    if (m_dialog && m_dialog->IsFinished())
        m_dialog = nullptr;
}

void Conversation::ListReplies()
{
    xr_vector<ui::TalkReply> replies;
    const auto add = [&replies](const shared_str& id, const shared_str& text, const CPhrase* phrase)
    {
        if (!text.empty())
            replies.push_back({id, StringTable().translate(text), phrase && phrase->ends_talk});
    };

    while (Goes())
    {
        if (!m_dialog)
        {
            m_actor->UpdateAvailableDialogs(m_partner_talk);
            for (const DIALOG_SHARED_PTR& topic : m_actor->AvailableDialogs())
                add(topic->GetDialogID(), topic->DialogCaption(), topic->GetPhrase("0"));
            break;
        }
        if (!m_dialog->IsWeSpeaking(m_actor) || m_dialog->PhraseList().empty())
            break;
        if (!m_dialog->allIsDummy())
        {
            for (const CPhrase* phrase : m_dialog->PhraseList())
                add(phrase->id, m_dialog->GetPhraseText(phrase->id), phrase);
            break;
        }
        // An empty phrase is said without the player.
        SayPhrase(Random.pick(m_dialog->PhraseList())->id);
    }

    ui::talk().replies.Set(std::move(replies));
    m_ask_again = false;
}

void Conversation::Hear(const shared_str& text, const pcstr speaker)
{
    if (Goes())
        Add(text, speaker, false);
}

void Conversation::Add(const shared_str& text, const pcstr speaker, const bool mine)
{
    if (text.empty())
        return;
    Voice(text.c_str());

    const shared_str words = StringTable().translate(text);
    GAME_NEWS_DATA news;
    news.m_type = GAME_NEWS_DATA::eTalk;
    news.news_caption = speaker;
    news.news_text = words;
    news.texture_name = mine ? m_actor->IconName() : m_partner->IconName();
    m_actor->AddGameNews(std::move(news), false);

    Put({.mine = mine, .name = speaker, .text = words});
}

// Money that changes hands is said as a sum with its sign, as the news of the screen say it. What is no bare number is
// a script's own words.
shared_str handed_words(const shared_str& caption, const shared_str& text)
{
    const auto said = [&caption](const pcstr id)
    {
        return !xr_strcmp(caption, id) || StringTable().translate(id) == caption;
    };
    const bool given = said("general_out_money");
    if ((!given && !said("general_in_money")) || text.empty() || text[std::strspn(text.c_str(), "0123456789")])
        return text;

    const int sum = atoi(text.c_str());
    return ui::change_words(given ? -sum : sum);
}

void Conversation::Hand(ui::TalkLine&& line)
{
    if (!Goes())
        return;

    GAME_NEWS_DATA news;
    news.m_type = GAME_NEWS_DATA::eTalk;
    news.news_caption = line.name;
    news.news_text = line.text;
    news.texture_name = line.picture;
    m_actor->AddGameNews(std::move(news), false);

    line.text = handed_words(line.name, line.text);
    Put(std::move(line));
}

void Conversation::Put(ui::TalkLine&& line)
{
    line.number = ++m_number;
    m_lines.push_back(std::move(line));
    ui::talk().history.Set(xr_vector<ui::TalkLine>(m_lines));
}

void Conversation::Trade()
{
    if (Goes() && m_actor->IsTradeEnabled() && m_partner->IsTradeEnabled())
        Cover(&CGameUI::StartTrade);
}

void Conversation::Cover(void (CGameUI::*open)(CInventoryOwner*, CInventoryOwner*))
{
    CGameUI* const game_ui = CurrentGameUI();
    if (!game_ui || !Goes())
        return;
    ui::talk().covered = true;
    InventoryUtilities::SendInfoToActor("ui_talk_hide");
    Silence();
    (game_ui->*open)(m_actor, m_partner);
}

// The words may have a record of the same name.
void Conversation::Voice(const pcstr text)
{
    Silence();

    // A recording is called by the identifier of the line. A script may give the words themselves: no file has a name so long.
    constexpr size_t LONGEST_NAME = 250;
    if (xr_strlen(text) > LONGEST_NAME)
        return;
    string_path file;
    xr_sprintf(file, "characters_voice" DELIMITER "dialogs" DELIMITER "%s.ogg", text);
    if (!FS.exist("$game_sounds$", file) || m_partner->say(file))
        return;
    m_voice.create(file, st_Effect, sg_SourceType);
    m_voice.play_at_pos(nullptr, Mouth());
}

void Conversation::Silence()
{
    if (m_actor && m_partner && m_partner->stop_saying())
        return;
    if (m_voice._feedback())
        m_voice.stop();
}

Fvector Conversation::Mouth() const
{
    Fvector at = m_partner->cast_game_object()->Position();
    at.y += g_talk->mouth_height;
    return at;
}

void Conversation::TurnToPartner()
{
    const CGameObject* const partner = m_partner->cast_game_object();
    CCameraBase* const camera = m_actor->cam_Active();

    Fvector at;
    partner->Center(at);
    at.y += partner->Radius() * g_talk->look_height;
    Fvector way;
    way.sub(at, camera->pose.position);
    float heading, pitch;
    way.getHP(heading, pitch);

    const auto turn = [](float& angle, const float to)
    {
        const TalkWindow& data = *g_talk;
        if (angle_difference(angle, to) > data.turn_slack)
            angle = angle_inertion_var(
                angle, to, data.turn_speed.x, data.turn_speed.y, deg2rad(data.farthest_aside), Device.fTimeDelta);
    };
    turn(camera->yaw, -heading);
    turn(camera->pitch, -pitch);
}

void write_sleep()
{
    u32 year = 0, month = 0, day = 0, hours = 0, minutes = 0, seconds = 0, milliseconds = 0;
    split_time(Level().GetGameTime(), year, month, day, hours, minutes, seconds, milliseconds);
    ui::sleep().minute = hours * 60 + minutes;
    ui::sleep().hours = psActorSleepTime;
}

// A command of the window: what it changed is shown in the same frame.
template <class... Args>
auto talk_command(void (Conversation::*act)(Args...))
{
    return [act](Args... args) -> pcstr
    {
        (*conversation.*act)(args...);
        ui::talk().Expire();
        return nullptr;
    };
}
} // namespace

void talk::hear(const shared_str& text, const pcstr speaker)
{
    if (conversation)
        conversation->Hear(text, speaker);
}

void talk::hand(const pcstr caption, const pcstr text, const pcstr picture, const pcstr look)
{
    if (conversation)
        conversation->Hand({.name = caption ? caption : "", .text = text ? text : "", .look = look,
            .picture = picture ? picture : ""});
}

void talk::hand(const pcstr text, const pcstr picture, const Frect& part, const pcstr look)
{
    if (conversation)
        conversation->Hand({.name = text ? text : "", .text = "", .look = look, .picture = picture ? picture : "",
            .part = part});
}

bool talk::is_heard(const CInventoryOwner& speaker) { return conversation && conversation->Hears(speaker); }

void sources::attach_talk()
{
    conversation = std::make_unique<Conversation>();

    ui::Talk& talk = ui::talk();
    talk.SetSource([] { conversation->Frame(); });
    talk.begin.Set(talk_command(&Conversation::Begin));
    talk.end.Set(talk_command(&Conversation::End));
    talk.say.Set(talk_command(&Conversation::Say));
    talk.trade.Set(talk_command(&Conversation::Trade));
    talk.repair.Set(talk_command(&Conversation::Repair));
    talk.refresh.Set(talk_command(&Conversation::AskAgain));

    ui::sleep().SetSource(write_sleep);
}

void sources::detach_talk()
{
    ui::Talk& talk = ui::talk();
    talk.SetSource({});
    talk.begin.Set({});
    talk.end.Set({});
    talk.say.Set({});
    talk.trade.Set({});
    talk.repair.Set({});
    talk.refresh.Set({});
    talk.history.Clear();
    talk.replies.Clear();
    ui::sleep().SetSource({});

    conversation.reset();
}
