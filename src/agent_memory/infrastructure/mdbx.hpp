#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_HPP_INCLUDED

/// \file mdbx.hpp
/// \brief Aggregate include for optional MDBX-backed infrastructure adapters.

#include "mdbx/MdbxCanonicalContentStore.hpp"
#include "mdbx/MdbxCanonicalFlatStorage.hpp"
#include "mdbx/MdbxCanonicalContentRouter.hpp"
#include "mdbx/MdbxFederatedCanonicalReader.hpp"
#include "mdbx/MdbxDocumentStorage.hpp"
#include "mdbx/MdbxResourceManifestStorage.hpp"
#include "mdbx/MdbxResourceFrontierSnapshot.hpp"
#include "mdbx/MdbxCurrentDerivedPublicationReader.hpp"
#include "mdbx/MdbxSnapshotRevisionBoundRetriever.hpp"
#include "mdbx/MdbxKb0RetrievalFacade.hpp"
#include "mdbx/MdbxStorageContext.hpp"
#include "mdbx/MdbxRevisionStore.hpp"
#include "mdbx/MdbxRevisionView.hpp"
#include "mdbx/MdbxStorageIdentityMapping.hpp"
#include "mdbx/MdbxExactIndexGenerationStore.hpp"
#include "mdbx/MdbxWorkspaceStorageRegistry.hpp"
#include "mdbx/MdbxDurableLexicalDocumentMemory.hpp"
#include "mdbx/MdbxPersistentLexicalIndex.hpp"
#include "mdbx/MdbxPersistentLexicalCandidateAdapter.hpp"
#include "mdbx/MdbxResourceImporter.hpp"
#include "mdbx/MdbxKnowledgeUnitStore.hpp"
#include "mdbx/MdbxKnowledgeUnitNumericKeyPilot.hpp"
#include "mdbx/MdbxKnowledgeUnitTypedStore.hpp"
#include "mdbx/MdbxProjectionStore.hpp"
#include "mdbx/MdbxDerivedPublicationStore.hpp"
#include "mdbx/MdbxArtifactCatalog.hpp"
#include "mdbx/MdbxResourceArtifactBindingStore.hpp"
#include "mdbx/MdbxVerifiedArtifactHydration.hpp"
#include "mdbx/MdbxAuthoritativeArticleHydration.hpp"
#include "mdbx/MdbxRawMarkdownProductIngestion.hpp"
#include "mdbx/MdbxPromptAssemblyProfileStorage.hpp"

#endif
