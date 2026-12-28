#include "pch.hpp"

#include "xrInterface/Views/Menu/MMSound.h"

#include "xrInterface/Model/Menu.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CMMSound::~CMMSound()
{
    m_whell.stop();
    m_whell_click.stop();
}

void CMMSound::Init(CUIXml& xml_doc, pcstr path)
{
    SoundMusicList music;
    const int tracks = xml_doc.GetNodesNum(path, 0, "menu_music");
    xml_doc.SetLocalRoot(xml_doc.NavigateToNode(path, 0));
    for (int i = 0; i < tracks; ++i)
        music.tracks.push_back({xml_doc.Read("menu_music", i, "")});
    xml_doc.SetLocalRoot(xml_doc.GetRoot());
    ui::menu().music(music);

    const auto load = [&](ref_sound& sound, pcstr name) {
        string256 node;
        string_path file;
        const pcstr source = xml_doc.Read(strconcat(node, path, ":", name), 0, "");
        if (FS.exist("$game_sounds$", strconcat(file, source, ".ogg")))
            sound.create(source, st_Effect, sg_SourceType);
    };
    load(m_whell, "whell_sound");
    load(m_whell_click, "whell_click");
}

void CMMSound::whell_Play()
{
    if (m_whell._handle() && !m_whell._feedback())
        m_whell.play(nullptr, sm_Looped | sm_2D);
}

void CMMSound::whell_Stop()
{
    if (m_whell._feedback())
        m_whell.stop();
}

void CMMSound::whell_Click()
{
    if (m_whell_click._handle())
        m_whell_click.play(nullptr, sm_2D);
}
