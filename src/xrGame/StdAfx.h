// What the whole game stands on: the base, the simulation and the kernel. Nothing of the game itself lies here: a file names
// the headers it uses, so that a change of one compiles again those who use it and nobody else.
#pragma once

#include "Common/Common.hpp"

#include "xrEngine/stdafx.h"

#include <cmath>
#include <queue>

#include "Common/GUID.hpp"
#include "Common/LevelStructure.hpp"
#include "Common/object_broker.h"
#include "Common/object_cloner.h"
#include "Common/object_comparer.h"
#include "Common/object_destroyer.h"
#include "Common/object_loader.h"
#include "Common/object_saver.h"

#include "xrCommon/misc_math_types.h"
#include "xrCommon/xr_hash_map.h"

#include "xrCore/_fbox2.h"
#include "xrCore/_plane2.h"
#include "xrCore/_vector3d_ext.h"
#include "xrCore/PostProcess/PPInfo.hpp"
#include "xrCore/XML/XMLDocument.hpp"
#include "xrCore/XMS/xms_core.h"
#include "xrCore/xrPool.h"

#include "Include/xrRender/animation_blend.h"
#include "Include/xrRender/animation_motion.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/RenderVisual.h"
#include "Include/xrRender/UIRender.h"
#include "Include/xrRender/UIShader.h"
#include "Include/xrRender/WallMarkArray.h"

#include "xrSound/SoundTypes.h"

#include "xrScriptEngine/Functor.hpp"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_space_forward.hpp"

#include "xrCDB/ISpatial.h"

#include "xrAICore/AISpaceBase.hpp"
#include "xrAICore/Components/condition_state.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/graph_abstract.h"
#include "xrAICore/Navigation/graph_edge.h"
#include "xrAICore/Navigation/graph_engine.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"

#include "xrPhysics/DamageSource.h"
#include "xrPhysics/debug_output.h"
#include "xrPhysics/IPhysicsShellHolder.h"
#include "xrPhysics/MathUtils.h"
#include "xrPhysics/PHItemList.h"
#include "xrPhysics/PHUpdateObject.h"
#include "xrPhysics/PhysicsShell.h"

#include "xrEngine/camera/CameraRig.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/CameraDefs.h"
#include "xrEngine/Effector.h"
#include "xrEngine/Feel_Sound.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/ICollidable.h"
#include "xrEngine/IObjectPhysicsCollision.h"
#include "xrEngine/IRenderable.h"
#include "xrEngine/ISheduled.h"
#include "xrEngine/PS_instance.h"
#include "xrEngine/StringTable/StringTable.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/xr_object.h"

#ifdef DEBUG
#include "Include/xrRender/DebugRender.h"
#endif
