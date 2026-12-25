// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "item/Artefact.h"
#include "object/parts/artefact_parts.h"
#include "base/parts/object_kind.h"

// The artefacts the game has class ids and script names for: an artefact and what its kind does on the ground.
using CMercuryBall = ObjectKind<WithParts<CArtefact, Parts::Rolling>, "CMercuryBall">;
using CGraviArtefact = ObjectKind<WithParts<CArtefact, Parts::Levitation>, "CGraviArtefact">;
using CBlackGraviArtefact = ObjectKind<WithParts<CArtefact, Parts::Levitation, Parts::Discharge>, "CBlackGraviArtefact">;
using CBastArtefact = ObjectKind<WithParts<CArtefact, Parts::Leaping>, "CBastArtefact">;
using CBlackDrops = ObjectKind<CArtefact, "CBlackDrops">;
using CDummyArtefact = ObjectKind<CArtefact, "CDummyArtefact">;
using CElectricBall = ObjectKind<CArtefact, "CElectricBall">;
using CFadedBall = ObjectKind<CArtefact, "CFadedBall">;
using CGalantineArtefact = ObjectKind<CArtefact, "CGalantineArtefact">;
using CRustyHairArtefact = ObjectKind<CArtefact, "CRustyHairArtefact">;
using CThornArtefact = ObjectKind<CArtefact, "CThornArtefact">;
using CZudaArtefact = ObjectKind<CArtefact, "CZudaArtefact">;
