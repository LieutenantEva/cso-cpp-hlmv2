#ifndef UTILITY_JSON_H
#define UTILITY_JSON_H

#include <map>
#include <string>
#include <vector>

namespace util
{
enum class JsonType
{
	Null,
	Bool,
	Number,
	String,
	Array,
	Object
};

class JsonValue final
{
public:
	using Array = std::vector<JsonValue>;
	using Object = std::map<std::string, JsonValue>;

	JsonValue() = default;
	explicit JsonValue(bool value) : m_Type(JsonType::Bool), m_Bool(value) {}
	explicit JsonValue(double value) : m_Type(JsonType::Number), m_Number(value) {}
	explicit JsonValue(std::string value) : m_Type(JsonType::String), m_String(std::move(value)) {}
	explicit JsonValue(Array value) : m_Type(JsonType::Array), m_Array(std::move(value)) {}
	explicit JsonValue(Object value) : m_Type(JsonType::Object), m_Object(std::move(value)) {}

	JsonType GetType() const { return m_Type; }
	bool IsNull() const { return m_Type == JsonType::Null; }
	bool IsBool() const { return m_Type == JsonType::Bool; }
	bool IsNumber() const { return m_Type == JsonType::Number; }
	bool IsString() const { return m_Type == JsonType::String; }
	bool IsArray() const { return m_Type == JsonType::Array; }
	bool IsObject() const { return m_Type == JsonType::Object; }

	bool AsBool(bool defaultValue = false) const;
	int AsInt(int defaultValue = 0) const;
	float AsFloat(float defaultValue = 0.0f) const;
	double AsDouble(double defaultValue = 0.0) const;
	const std::string& AsString() const;
	const Array& AsArray() const;
	const Object& AsObject() const;

	bool HasKey(const std::string& key) const;
	const JsonValue& Get(const std::string& key) const;

	bool GetBool(const std::string& key, bool defaultValue = false) const;
	int GetInt(const std::string& key, int defaultValue = 0) const;
	float GetFloat(const std::string& key, float defaultValue = 0.0f) const;
	std::string GetString(const std::string& key, const std::string& defaultValue = "") const;

	static bool Parse(const std::string& input, JsonValue& outValue, std::string* pOutError = nullptr);

private:
	JsonType m_Type = JsonType::Null;
	bool m_Bool = false;
	double m_Number = 0.0;
	std::string m_String;
	Array m_Array;
	Object m_Object;
};
} // namespace util

#endif // UTILITY_JSON_H
