#ifndef SIMPLE_JSON_H
#define SIMPLE_JSON_H

#include <map>
#include <memory>
#include <string>
#include <vector>

class SimpleJson {
public:
    enum Type {
        OBJECT,
        ARRAY,
        STRING,
        NUMBER,
        BOOLEAN,
        NULL_TYPE
    };

private:
    Type type_;
    std::string string_value_;
    double number_value_;
    bool bool_value_;
    std::map<std::string, std::shared_ptr<SimpleJson>> object_value_;
    std::vector<std::shared_ptr<SimpleJson>> array_value_;

public:
    SimpleJson(Type type = NULL_TYPE);

    static SimpleJson parseFile(const std::string& filename);
    static SimpleJson parseString(const std::string& json_str);

    bool isObject() const { return type_ == OBJECT; }
    bool isArray() const { return type_ == ARRAY; }
    bool isString() const { return type_ == STRING; }
    bool isNumber() const { return type_ == NUMBER; }
    bool isBool() const { return type_ == BOOLEAN; }
    bool isNull() const { return type_ == NULL_TYPE; }

    std::string asString() const;
    double asDouble() const;
    int asInt() const;
    bool asBool() const;

    SimpleJson& operator[](const std::string& key);
    const SimpleJson& operator[](const std::string& key) const;
    bool hasKey(const std::string& key) const;

    SimpleJson& operator[](size_t index);
    const SimpleJson& operator[](size_t index) const;
    size_t size() const;

    void setString(const std::string& value);
    void setNumber(double value);
    void setBool(bool value);
    void setObject();
    void setArray();

private:
    static SimpleJson parseValue(const std::string& json, size_t& pos);
    static SimpleJson parseObject(const std::string& json, size_t& pos);
    static SimpleJson parseArray(const std::string& json, size_t& pos);
    static SimpleJson parseString(const std::string& json, size_t& pos);
    static SimpleJson parseNumber(const std::string& json, size_t& pos);
    static void skipWhitespace(const std::string& json, size_t& pos);
    static std::string readFile(const std::string& filename);

    static SimpleJson null_json_;
};

#endif  // SIMPLE_JSON_H
