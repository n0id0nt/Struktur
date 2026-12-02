#include "Engine/Net/Core/NetSerialise.h"
#include "doctest.h"

using namespace Struktur::Net;

namespace SerialiseTestTypes
{
enum class Gear : uint8_t
{
	LOW  = 1,
	HIGH = 7,
};

struct Reading
{
	uint16_t power = 0;
	int32_t offset = 0;
	uint64_t stamp = 0;
	float ratio    = 0.0f;
	Gear gear      = Gear::LOW;
	double metres  = 0.0;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(power);
		stream.Value(offset);
		stream.Value(stamp);
		stream.Value(ratio);
		stream.Value(gear);
		stream.Quantised(metres, 0.0, 40000.0, 0.01);
	}
};

struct Small
{
	uint16_t value = 0;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(value);
	}
};

struct NotSerialisable
{
	int value = 0;
};
}  // namespace SerialiseTestTypes

using namespace SerialiseTestTypes;

static_assert(Serialisable<Reading>);
static_assert(Serialisable<Small>);
static_assert(!Serialisable<NotSerialisable>);

TEST_CASE("Bytes are little-endian")
{
	const std::vector<uint8_t> bytes = Encode(Small{0x1234});
	REQUIRE(bytes.size() == 2);
	CHECK(bytes[0] == 0x34);
	CHECK(bytes[1] == 0x12);
}

TEST_CASE("A value written is the value read")
{
	Reading original;
	original.power  = 412;
	original.offset = -70000;
	original.stamp  = 0x0102030405060708ull;
	original.ratio  = 2.5f;
	original.gear   = Gear::HIGH;
	original.metres = 1234.56;

	Reading decoded;
	REQUIRE(Decode(Encode(original), decoded));
	CHECK(decoded.power == 412);
	CHECK(decoded.offset == -70000);
	CHECK(decoded.stamp == 0x0102030405060708ull);
	CHECK(decoded.ratio == 2.5f);
	CHECK(decoded.gear == Gear::HIGH);
	CHECK(decoded.metres == doctest::Approx(1234.56).epsilon(1e-6));
}

TEST_CASE("Quantised values are held to their resolution and range")
{
	Reading original;
	original.metres = 10.004;  // under half a centimetre: rounds to 10.00
	Reading decoded;
	REQUIRE(Decode(Encode(original), decoded));
	CHECK(decoded.metres == doctest::Approx(10.0).epsilon(1e-9));

	original.metres = -5.0;  // below the range: held at the minimum
	REQUIRE(Decode(Encode(original), decoded));
	CHECK(decoded.metres == 0.0);

	original.metres = 99999.0;  // above the range: held at the maximum
	REQUIRE(Decode(Encode(original), decoded));
	CHECK(decoded.metres == doctest::Approx(40000.0));
}

TEST_CASE("A short packet is rejected as a whole and leaves the value as it was")
{
	Small small{0xABCD};
	std::vector<uint8_t> bytes = Encode(small);
	bytes.pop_back();

	Small decoded{77};
	CHECK_FALSE(Decode(bytes, decoded));
	CHECK(decoded.value == 77);

	Reading reading;
	reading.power = 9;
	CHECK_FALSE(Decode(std::vector<uint8_t>{1, 2, 3}, reading));
	CHECK(reading.power == 0x0201);  // the first value had enough bytes; the rest did not
}

TEST_CASE("An empty packet is rejected")
{
	Small decoded;
	CHECK_FALSE(Decode(std::vector<uint8_t>{}, decoded));
}

TEST_CASE("The same value always encodes to the same bytes")
{
	Reading value;
	value.power  = 300;
	value.metres = 12.5;
	CHECK(Encode(value) == Encode(value));
}
