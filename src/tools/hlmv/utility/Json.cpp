#include "Json.h"

#include <cctype>
#include <cstdlib>

namespace util
{
namespace
{
const JsonValue g_NullJsonValue;
const std::string g_EmptyString;
const JsonValue::Array g_EmptyArray;
const JsonValue::Object g_EmptyObject;

class JsonParser final
{
public:
	explicit JsonParser(const std::string& input)
		: m_Input(input)
		, m_Pos(0)
	{
	}

	bool ParseRoot(JsonValue& outValue, std::string* pOutError)
	{
		SkipWhitespaceAndComments();
		if (!ParseValue(outValue))
		{
			if (pOutError)
			{
				*pOutError = m_Error;
			}
			return false;
		}
		SkipWhitespaceAndComments();
		if (m_Pos != m_Input.size())
		{
			m_Error = "Unexpected trailing characters in JSON";
			if (pOutError)
			{
				*pOutError = m_Error;
			}
			return false;
		}
		return true;
	}

private:
	void SkipWhitespaceAndComments()
	{
		while (m_Pos < m_Input.size())
		{
			const char c = m_Input[m_Pos];
			if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
			{
				++m_Pos;
				continue;
			}
			if (c == '/' && m_Pos + 1 < m_Input.size())
			{
				if (m_Input[m_Pos + 1] == '/')
				{
					m_Pos += 2;
					while (m_Pos < m_Input.size() && m_Input[m_Pos] != '\n')
					{
						++m_Pos;
					}
					continue;
				}
				if (m_Input[m_Pos + 1] == '*')
				{
					m_Pos += 2;
					while (m_Pos + 1 < m_Input.size() &&
						   !(m_Input[m_Pos] == '*' && m_Input[m_Pos + 1] == '/'))
					{
						++m_Pos;
					}
					if (m_Pos + 1 < m_Input.size())
					{
						m_Pos += 2;
					}
					continue;
				}
			}
			break;
		}
	}

	bool ParseValue(JsonValue& outValue)
	{
		SkipWhitespaceAndComments();
		if (m_Pos >= m_Input.size())
		{
			m_Error = "Unexpected end of JSON input";
			return false;
		}

		const char c = m_Input[m_Pos];
		if (c == '{')
			return ParseObject(outValue);
		if (c == '[')
			return ParseArray(outValue);
		if (c == '"')
		{
			std::string str;
			if (!ParseString(str))
				return false;
			outValue = JsonValue(std::move(str));
			return true;
		}
		if (c == 't' && m_Input.compare(m_Pos, 4, "true") == 0)
		{
			m_Pos += 4;
			outValue = JsonValue(true);
			return true;
		}
		if (c == 'f' && m_Input.compare(m_Pos, 5, "false") == 0)
		{
			m_Pos += 5;
			outValue = JsonValue(false);
			return true;
		}
		if (c == 'n' && m_Input.compare(m_Pos, 4, "null") == 0)
		{
			m_Pos += 4;
			outValue = JsonValue();
			return true;
		}
		if (c == '-' || std::isdigit(static_cast<unsigned char>(c)))
		{
			return ParseNumber(outValue);
		}

		m_Error = std::string("Unexpected character in JSON: ") + c;
		return false;
	}

	bool ParseObject(JsonValue& outValue)
	{
		++m_Pos; // '{'
		JsonValue::Object obj;
		SkipWhitespaceAndComments();
		if (m_Pos < m_Input.size() && m_Input[m_Pos] == '}')
		{
			++m_Pos;
			outValue = JsonValue(std::move(obj));
			return true;
		}

		while (true)
		{
			SkipWhitespaceAndComments();
			if (m_Pos >= m_Input.size() || m_Input[m_Pos] != '"')
			{
				m_Error = "Expected string key in JSON object";
				return false;
			}

			std::string key;
			if (!ParseString(key))
				return false;

			SkipWhitespaceAndComments();
			if (m_Pos >= m_Input.size() || m_Input[m_Pos] != ':')
			{
				m_Error = "Expected ':' after JSON object key";
				return false;
			}
			++m_Pos;

			JsonValue val;
			if (!ParseValue(val))
				return false;

			obj[std::move(key)] = std::move(val);

			SkipWhitespaceAndComments();
			if (m_Pos >= m_Input.size())
			{
				m_Error = "Unterminated JSON object";
				return false;
			}
			if (m_Input[m_Pos] == '}')
			{
				++m_Pos;
				break;
			}
			if (m_Input[m_Pos] != ',')
			{
				m_Error = "Expected ',' or '}' in JSON object";
				return false;
			}
			++m_Pos;

			SkipWhitespaceAndComments();
			if (m_Pos < m_Input.size() && m_Input[m_Pos] == '}')
			{
				++m_Pos;
				break;
			}
		}

		outValue = JsonValue(std::move(obj));
		return true;
	}

	bool ParseArray(JsonValue& outValue)
	{
		++m_Pos; // '['
		JsonValue::Array arr;
		SkipWhitespaceAndComments();
		if (m_Pos < m_Input.size() && m_Input[m_Pos] == ']')
		{
			++m_Pos;
			outValue = JsonValue(std::move(arr));
			return true;
		}

		while (true)
		{
			JsonValue elem;
			if (!ParseValue(elem))
				return false;
			arr.emplace_back(std::move(elem));

			SkipWhitespaceAndComments();
			if (m_Pos >= m_Input.size())
			{
				m_Error = "Unterminated JSON array";
				return false;
			}
			if (m_Input[m_Pos] == ']')
			{
				++m_Pos;
				break;
			}
			if (m_Input[m_Pos] != ',')
			{
				m_Error = "Expected ',' or ']' in JSON array";
				return false;
			}
			++m_Pos;

			SkipWhitespaceAndComments();
			if (m_Pos < m_Input.size() && m_Input[m_Pos] == ']')
			{
				++m_Pos;
				break;
			}
		}

		outValue = JsonValue(std::move(arr));
		return true;
	}

	bool ParseString(std::string& outStr)
	{
		++m_Pos; // '"'
		outStr.clear();
		while (m_Pos < m_Input.size())
		{
			const char c = m_Input[m_Pos++];
			if (c == '"')
			{
				return true;
			}
			if (c == '\\')
			{
				if (m_Pos >= m_Input.size())
				{
					m_Error = "Unterminated escape sequence in JSON string";
					return false;
				}
				const char esc = m_Input[m_Pos++];
				switch (esc)
				{
				case '"': outStr.push_back('"'); break;
				case '\\': outStr.push_back('\\'); break;
				case '/': outStr.push_back('/'); break;
				case 'b': outStr.push_back('\b'); break;
				case 'f': outStr.push_back('\f'); break;
				case 'n': outStr.push_back('\n'); break;
				case 'r': outStr.push_back('\r'); break;
				case 't': outStr.push_back('\t'); break;
				case 'u':
					if (m_Pos + 4 > m_Input.size())
					{
						m_Error = "Invalid unicode escape in JSON string";
						return false;
					}
					m_Pos += 4;
					outStr.push_back('?');
					break;
				default:
					outStr.push_back(esc);
					break;
				}
			}
			else
			{
				outStr.push_back(c);
			}
		}
		m_Error = "Unterminated JSON string";
		return false;
	}

	bool ParseNumber(JsonValue& outValue)
	{
		const char* pStart = m_Input.c_str() + m_Pos;
		char* pEnd = nullptr;
		const double val = std::strtod(pStart, &pEnd);
		if (pEnd == pStart)
		{
			m_Error = "Invalid number in JSON";
			return false;
		}
		m_Pos += static_cast<size_t>(pEnd - pStart);
		outValue = JsonValue(val);
		return true;
	}

	const std::string& m_Input;
	size_t m_Pos;
	std::string m_Error;
};
} // namespace

bool JsonValue::AsBool(bool defaultValue) const
{
	return m_Type == JsonType::Bool ? m_Bool : defaultValue;
}

int JsonValue::AsInt(int defaultValue) const
{
	return m_Type == JsonType::Number ? static_cast<int>(m_Number) : defaultValue;
}

float JsonValue::AsFloat(float defaultValue) const
{
	return m_Type == JsonType::Number ? static_cast<float>(m_Number) : defaultValue;
}

double JsonValue::AsDouble(double defaultValue) const
{
	return m_Type == JsonType::Number ? m_Number : defaultValue;
}

const std::string& JsonValue::AsString() const
{
	return m_Type == JsonType::String ? m_String : g_EmptyString;
}

const JsonValue::Array& JsonValue::AsArray() const
{
	return m_Type == JsonType::Array ? m_Array : g_EmptyArray;
}

const JsonValue::Object& JsonValue::AsObject() const
{
	return m_Type == JsonType::Object ? m_Object : g_EmptyObject;
}

bool JsonValue::HasKey(const std::string& key) const
{
	if (m_Type != JsonType::Object)
		return false;
	return m_Object.find(key) != m_Object.end();
}

const JsonValue& JsonValue::Get(const std::string& key) const
{
	if (m_Type != JsonType::Object)
		return g_NullJsonValue;
	const auto it = m_Object.find(key);
	return it != m_Object.end() ? it->second : g_NullJsonValue;
}

bool JsonValue::GetBool(const std::string& key, bool defaultValue) const
{
	return Get(key).AsBool(defaultValue);
}

int JsonValue::GetInt(const std::string& key, int defaultValue) const
{
	return Get(key).AsInt(defaultValue);
}

float JsonValue::GetFloat(const std::string& key, float defaultValue) const
{
	return Get(key).AsFloat(defaultValue);
}

std::string JsonValue::GetString(const std::string& key, const std::string& defaultValue) const
{
	const auto& val = Get(key);
	return val.IsString() ? val.AsString() : defaultValue;
}

bool JsonValue::Parse(const std::string& input, JsonValue& outValue, std::string* pOutError)
{
	JsonParser parser(input);
	return parser.ParseRoot(outValue, pOutError);
}
} // namespace util
