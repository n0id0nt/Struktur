#pragma once

// One Serialise(stream) per type, used for both directions, so reading and writing can't drift apart. The engine has no
// other binary serialiser (saves use nlohmann::json, Wren uses Json), and the event payload type Callback::Variant can
// hold a UI::UIElement*, so it can never be the wire format.
//
//   struct Move { uint16_t power = 0; template <typename Stream> void Serialise(Stream& stream) { stream.Value(power); } };
//   std::vector<uint8_t> bytes = Encode(Move{250});
//   Move decoded;
//   bool ok = Decode(bytes, decoded);  // false for a short packet, which is rejected as a whole
//
// Bytes are little-endian whatever the machine is, so every platform reads every other's packets.

#include <algorithm>
#include <bit>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace Struktur::Net
{
class WriteStream
{
public:
	static constexpr bool WRITING = true;

	template <std::integral Integer>
	void Value(Integer& value)
	{
		using Unsigned      = std::make_unsigned_t<Integer>;
		const Unsigned bits = static_cast<Unsigned>(value);
		for (size_t index = 0; index < sizeof(Integer); ++index)
		{
			m_bytes.push_back(static_cast<uint8_t>(bits >> (8 * index)));
		}
	}
	void Value(float& value)
	{
		uint32_t bits = std::bit_cast<uint32_t>(value);
		Value(bits);
	}
	template <typename Enum>
	    requires std::is_enum_v<Enum>
	void Value(Enum& value)
	{
		auto raw = static_cast<std::underlying_type_t<Enum>>(value);
		Value(raw);
	}
	// Fixed-point in [minimum, maximum] at `resolution` (for example a distance to 1 cm), in four bytes.
	void Quantised(double& value, double minimum, double maximum, double resolution)
	{
		const double clamped = std::clamp(value, minimum, maximum);
		uint32_t steps       = static_cast<uint32_t>(std::llround((clamped - minimum) / resolution));
		Value(steps);
	}
	bool IsOk() const
	{
		return true;
	}
	const std::vector<uint8_t>& GetBytes() const
	{
		return m_bytes;
	}

private:
	std::vector<uint8_t> m_bytes;
};

// Reads from bytes it does not own: they must outlive the stream.
class ReadStream
{
public:
	static constexpr bool WRITING = false;

	explicit ReadStream(const std::vector<uint8_t>& bytes) : m_bytes(bytes) {}

	template <std::integral Integer>
	void Value(Integer& value)
	{
		using Unsigned = std::make_unsigned_t<Integer>;
		if (m_position + sizeof(Integer) > m_bytes.size())
		{
			m_ok = false;  // a short packet is rejected as a whole; values are left as they were
			return;
		}
		Unsigned bits = 0;
		for (size_t index = 0; index < sizeof(Integer); ++index)
		{
			bits |= static_cast<Unsigned>(static_cast<Unsigned>(m_bytes[m_position + index]) << (8 * index));
		}
		m_position += sizeof(Integer);
		value = static_cast<Integer>(bits);
	}
	void Value(float& value)
	{
		uint32_t bits = 0;
		Value(bits);
		value = std::bit_cast<float>(bits);
	}
	template <typename Enum>
	    requires std::is_enum_v<Enum>
	void Value(Enum& value)
	{
		std::underlying_type_t<Enum> raw{};
		Value(raw);
		value = static_cast<Enum>(raw);
	}
	void Quantised(double& value, double minimum, double maximum, double resolution)
	{
		uint32_t steps = 0;
		Value(steps);
		value = std::min(maximum, minimum + static_cast<double>(steps) * resolution);
	}
	bool IsOk() const
	{
		return m_ok;
	}

private:
	const std::vector<uint8_t>& m_bytes;
	size_t m_position = 0;
	bool m_ok         = true;
};

template <typename Type>
concept Serialisable = requires(Type& value, WriteStream& writer, ReadStream& reader) {
	value.Serialise(writer);
	value.Serialise(reader);
};

template <Serialisable Type>
std::vector<uint8_t> Encode(const Type& value)
{
	WriteStream writer;
	Type copy = value;  // Serialise is non-const so one function serves both directions
	copy.Serialise(writer);
	return writer.GetBytes();
}

template <Serialisable Type>
bool Decode(const std::vector<uint8_t>& bytes, Type& out)
{
	ReadStream reader(bytes);
	out.Serialise(reader);
	return reader.IsOk();
}
}  // namespace Struktur::Net
