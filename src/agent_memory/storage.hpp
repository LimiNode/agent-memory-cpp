#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_HPP_INCLUDED

/// \file storage.hpp
/// \brief Public aggregate include for storage domain headers.

#include "domain.hpp"

#include "storage/IDocumentStorage.hpp"
#include "storage/CanonicalContentStore.hpp"
#include "storage/ConversationStore.hpp"
#include "storage/DurableRecordStore.hpp"
#include "storage/CanonicalFlatStorage.hpp"
#include "storage/CanonicalNavigationStore.hpp"
#include "storage/FileRawBlobStore.hpp"
#include "storage/IResourceIndexRecordOwnerStorage.hpp"
#include "storage/IResourceManifestStorage.hpp"
#include "storage/IKnowledgeUnitStore.hpp"
#include "storage/IProjectionStore.hpp"
#include "storage/ResourceArtifactBinding.hpp"
#include "storage/IDerivedPublicationStore.hpp"
#include "storage/DerivedPublicationAdmission.hpp"
#include "storage/IPromptAssemblyProfileStorage.hpp"
#include "storage/StorageIdentityMapping.hpp"
#include "storage/ManagedMemoryFacade.hpp"

#endif
