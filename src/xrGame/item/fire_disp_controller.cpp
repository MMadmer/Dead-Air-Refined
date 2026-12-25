#include "StdAfx.h"
#include "item/fire_disp_controller.h"
#include "item/Inventory.h"
#include "item/Weapon.h"
#include "object/Level.h"
#include "item/InventoryOwner.h"
#include "object/IPlayer.h"
#include "xrEngine/IGame_Level.h"

float const CFireDispertionController::default_inertion = 5.91f; // time to pass value of dispertion = 1

CFireDispertionController::CFireDispertionController()
{
    start_disp = 0.f;
    end_disp = 0.f;
    start_time = 0.f;
    current_disp = 0.f;
}

void CFireDispertionController::SetDispertion(float const new_disp)
{
    if (!fsimilar(new_disp, end_disp))
    {
        start_disp = fsimilar(start_disp, 0.f) ? new_disp : current_disp;
        end_disp = new_disp;
        start_time = Device.fTimeGlobal;
    }
    Update();
}

float CFireDispertionController::GetCurrentDispertion() const { return current_disp; }
void CFireDispertionController::Update()
{
    float tmp_inertion = default_inertion;
    if (IPlayer* const player = player_of(Level().CurrentEntity()))
    {
        CWeapon* tmp_weapon = smart_cast<CWeapon*>(player->carrier().inventory().ActiveItem());
        if (tmp_weapon)
        {
            tmp_inertion = tmp_weapon->GetCrosshairInertion();
        }
    }
    float diff_time = tmp_inertion * _abs(end_disp - start_disp);
    float end_time = start_time + diff_time;
    float current_time = Device.fTimeGlobal;
    if (end_time == start_time)
    {
        current_disp = end_disp;
        return;
    }
    if (current_time > end_time)
    {
        current_disp = end_disp;
        return;
    }
    current_disp = start_disp + ((end_disp - start_disp) * ((current_time - start_time) / (end_time - start_time)));
}
