#include <cstring>

#include "Engine/Net/Core/NetKnowledge.h"
#include "doctest.h"

using namespace Struktur::Net;

namespace TestTypes
{
struct Scenery
{
};
struct Distance
{
};
struct Reading
{
};
struct Request
{
};
struct Settings
{
};
struct Route
{
};
struct Untagged
{
};
}  // namespace TestTypes

STRUKTUR_NET_KNOWLEDGE(TestTypes::Scenery, LOCAL)
STRUKTUR_NET_KNOWLEDGE(TestTypes::Distance, BLACKBOARD)
STRUKTUR_NET_KNOWLEDGE(TestTypes::Reading, PRIVATE_OWNED)
STRUKTUR_NET_KNOWLEDGE(TestTypes::Request, PREDICTED)
STRUKTUR_NET_KNOWLEDGE(TestTypes::Settings, REPLICATED)
STRUKTUR_NET_KNOWLEDGE(TestTypes::Route, IMMUTABLE)

using namespace TestTypes;

// The class rules are compile-time facts, so they are asserted at compile time too.
static_assert(!Tagged<Untagged>, "a type with no tag is not tagged");
static_assert(AllTagged<Scenery, Distance, Reading, Request, Settings, Route>());
static_assert(!AllTagged<Scenery, Untagged>());

static_assert(!NetVisible<Scenery>, "local data never leaves the machine");
static_assert(!NetVisible<Distance>, "a blackboard never leaves the machine");
static_assert(NetVisible<Reading> && NetVisible<Request> && NetVisible<Settings> && NetVisible<Route>);
static_assert(!NetVisible<Untagged>);

static_assert(ServerAuthored<Settings> && ServerAuthored<Request> && ServerAuthored<Route>);
static_assert(!ServerAuthored<Reading>, "the owner is the source of private-owned data");
static_assert(!ServerAuthored<Scenery> && !ServerAuthored<Distance>);

static_assert(ClientSourced<Reading>);
static_assert(!ClientSourced<Settings> && !ClientSourced<Scenery>);

TEST_CASE("A tag gives a type its knowledge class")
{
	CHECK(KNOWLEDGE_OF<Scenery> == Knowledge::LOCAL);
	CHECK(KNOWLEDGE_OF<Distance> == Knowledge::BLACKBOARD);
	CHECK(KNOWLEDGE_OF<Reading> == Knowledge::PRIVATE_OWNED);
	CHECK(KNOWLEDGE_OF<Settings> == Knowledge::REPLICATED);
	CHECK(KNOWLEDGE_OF<Request> == Knowledge::PREDICTED);
	CHECK(KNOWLEDGE_OF<Route> == Knowledge::IMMUTABLE);
}

TEST_CASE("Knowledge classes have names")
{
	CHECK(std::strcmp(ToString(Knowledge::LOCAL), "Local") == 0);
	CHECK(std::strcmp(ToString(Knowledge::BLACKBOARD), "Blackboard") == 0);
	CHECK(std::strcmp(ToString(Knowledge::PRIVATE_OWNED), "PrivateOwned") == 0);
	CHECK(std::strcmp(ToString(Knowledge::REPLICATED), "Replicated") == 0);
	CHECK(std::strcmp(ToString(Knowledge::PREDICTED), "Predicted") == 0);
	CHECK(std::strcmp(ToString(Knowledge::IMMUTABLE), "Immutable") == 0);
	CHECK(std::strcmp(ToString(static_cast<Knowledge>(200)), "Unknown") == 0);
}
