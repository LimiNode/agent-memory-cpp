#pragma once
#ifndef AGENT_MEMORY_HEADER_RETRIEVAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_RETRIEVAL_HPP_INCLUDED

/// \file retrieval.hpp
/// \brief Public aggregate include for retrieval domain headers.

#include "domain.hpp"
#include "embedding.hpp"
#include "lexical.hpp"
#include "memory.hpp"

#include "retrieval/BoWTokenizer.hpp"
#include "retrieval/HybridRetrievalEngine.hpp"
#include "retrieval/OriginalProjection.hpp"
#include "retrieval/ProjectionAwareLexicalRetriever.hpp"
#include "retrieval/RevisionBoundRetrieval.hpp"
#include "retrieval/RevisionBoundRetrievalTrace.hpp"
#include "retrieval/RevisionRetriever.hpp"
#include "retrieval/IRetrievalEngine.hpp"
#include "retrieval/IRetriever.hpp"
#include "retrieval/Retrieval.hpp"
#include "retrieval/TextQueryPipeline.hpp"

#endif
