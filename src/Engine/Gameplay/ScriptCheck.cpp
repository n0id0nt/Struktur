#include "ScriptCheck.h"

#include <cctype>
#include <cstddef>
#include <format>
#include <vector>

namespace Struktur::Gameplay
{
static bool IsNameStart(char character)
{
	return std::isalpha(static_cast<unsigned char>(character)) != 0 || character == '_';
}

static bool IsNamePart(char character)
{
	return IsNameStart(character) || std::isdigit(static_cast<unsigned char>(character)) != 0;
}

// Just enough of Wren's lexer to skip comments and strings, count braces and see names.
struct ScriptScanner
{
	std::string_view source;
	size_t position = 0;
	int line        = 1;
	int braces      = 0;
	// For each "%(" inside a string that is still open: how many parentheses are open inside it.
	std::vector<int> interpolations;

	char Peek(size_t ahead = 0) const
	{
		return position + ahead < source.size() ? source[position + ahead] : '\0';
	}

	void Advance()
	{
		if (Peek() == '\n')
		{
			++line;
		}
		++position;
	}

	void SkipLineComment()
	{
		while (position < source.size() && Peek() != '\n')
		{
			Advance();
		}
	}

	// Block comments nest.
	void SkipBlockComment()
	{
		int depth = 0;
		while (position < source.size())
		{
			if (Peek() == '/' && Peek(1) == '*')
			{
				++depth;
				position += 2;
			}
			else if (Peek() == '*' && Peek(1) == '/')
			{
				position += 2;
				if (--depth == 0)
				{
					return;
				}
			}
			else
			{
				Advance();
			}
		}
	}

	void SkipRawString()
	{
		position += 3;
		while (position < source.size() && !(Peek() == '"' && Peek(1) == '"' && Peek(2) == '"'))
		{
			Advance();
		}
		position += 3;
	}

	// From inside a string: stops after its closing quote, or after a "%(" whose code is scanned like any other.
	void SkipString()
	{
		while (position < source.size())
		{
			if (Peek() == '\\')
			{
				Advance();
				Advance();
			}
			else if (Peek() == '"')
			{
				Advance();
				return;
			}
			else if (Peek() == '%' && Peek(1) == '(')
			{
				position += 2;
				interpolations.push_back(0);
				return;
			}
			else
			{
				Advance();
			}
		}
	}

	std::string_view ReadName()
	{
		const size_t start = position;
		while (IsNamePart(Peek()))
		{
			++position;
		}
		return source.substr(start, position - start);
	}
};

std::string FindScriptData(std::string_view source)
{
	ScriptScanner scanner{source};
	while (scanner.position < source.size())
	{
		const char character = scanner.Peek();
		if (character == '/' && scanner.Peek(1) == '/')
		{
			scanner.SkipLineComment();
		}
		else if (character == '/' && scanner.Peek(1) == '*')
		{
			scanner.SkipBlockComment();
		}
		else if (character == '"' && scanner.Peek(1) == '"' && scanner.Peek(2) == '"')
		{
			scanner.SkipRawString();
		}
		else if (character == '"')
		{
			scanner.Advance();
			scanner.SkipString();
		}
		else if (IsNameStart(character))
		{
			const std::string_view name = scanner.ReadName();
			if (name.starts_with("__"))
			{
				return std::format("line {}: static field '{}'", scanner.line, name);
			}
			if (name.starts_with("_"))
			{
				return std::format("line {}: instance field '{}'", scanner.line, name);
			}
			if (name == "var" && scanner.braces == 0)
			{
				return std::format("line {}: module variable", scanner.line);
			}
		}
		else if (std::isdigit(static_cast<unsigned char>(character)) != 0)
		{
			scanner.ReadName();  // a number, with whatever letters it has (0xFF, 1e5)
		}
		else
		{
			if (character == '{')
			{
				++scanner.braces;
			}
			else if (character == '}')
			{
				--scanner.braces;
			}
			else if (character == '(' && !scanner.interpolations.empty())
			{
				++scanner.interpolations.back();
			}
			else if (character == ')' && !scanner.interpolations.empty())
			{
				if (scanner.interpolations.back() == 0)
				{
					scanner.interpolations.pop_back();
					scanner.Advance();
					scanner.SkipString();
					continue;
				}
				--scanner.interpolations.back();
			}
			scanner.Advance();
		}
	}
	return {};
}
}  // namespace Struktur::Gameplay
