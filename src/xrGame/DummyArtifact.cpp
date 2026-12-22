///////////////////////////////////////////////////////////////
// DummyArtifact.cpp
// DummyArtefact - артефакт пустышка
///////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "DummyArtifact.h"
#include "xrPhysics/PhysicsShell.h"

CDummyArtefact::CDummyArtefact() {}
CDummyArtefact::~CDummyArtefact() {}
void CDummyArtefact::Load(LPCSTR section) { inherited::Load(section); }
