// JSON plugin, adapted from Go Watanabe's Kirikiri plugin (c) 2007.
// wamsoft/json 331577f704d1d64c648646f2a4fdfd4b816f9387, Kirikiri license.
// Use KR2's native dispatch and virtual storage, not a Windows import stub.
#define NCB_MODULE_NAME TJS_W("json.dll")
#include "tp_stub.h"
#include "ncbind.hpp"
#include "BinaryStream.h"
#include <boost/locale/encoding_utf.hpp>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string_view>

namespace {
constexpr unsigned MaxDepth = 128;

// KRZ accepts comments, single quotes, semicolons, =/=>, void and array holes.
// Never evaluate the input as TJS.
class Reader {
    std::u16string_view text;
    size_t pos = 0;

    [[noreturn]] void fail() const {
        throw eTJSError(ttstr(u"Invalid JSON at offset ") + ttstr((tjs_int64)pos));
    }
    bool take(char16_t c) {
        if(pos == text.size() || text[pos] != c) return false;
        ++pos;
        return true;
    }
    void space() {
        while(pos < text.size()) {
            if(text[pos] <= ' ' || text[pos] == 0xfeff) {
                ++pos;
            } else if(text[pos] == '#' || text.substr(pos, 2) == u"//") {
                while(pos < text.size() && text[pos] != '\n' && text[pos] != '\r') ++pos;
            } else if(text.substr(pos, 2) == u"/*") {
                auto end = text.find(u"*/", pos + 2);
                if(end == text.npos) fail();
                pos = end + 2;
            } else break;
        }
    }
    char16_t hex(unsigned digits) {
        unsigned value = 0;
        while(digits--) {
            if(pos == text.size()) fail();
            auto c = text[pos++];
            value *= 16;
            if(c >= '0' && c <= '9') value += c - '0';
            else if(c >= 'a' && c <= 'f') value += c - 'a' + 10;
            else if(c >= 'A' && c <= 'F') value += c - 'A' + 10;
            else fail();
        }
        return static_cast<char16_t>(value);
    }
    ttstr quoted() {
        const auto quote = text[pos++];
        std::u16string out;
        while(pos < text.size()) {
            auto c = text[pos++];
            if(c == quote) return ttstr(out);
            if(!c || c == '\n' || c == '\r') fail();
            if(c == '\\') {
                if(pos == text.size()) fail();
                c = text[pos++];
                switch(c) {
                    case 'b': c = '\b'; break;
                    case 'f': c = '\f'; break;
                    case 'n': c = '\n'; break;
                    case 'r': c = '\r'; break;
                    case 't': c = '\t'; break;
                    case 'u': c = hex(4); break;
                    case 'x': c = hex(2); break;
                }
            }
            if(!c) fail(); // TJS strings cannot represent embedded NUL.
            out += c;
        }
        fail();
    }
    void value(tTJSVariant &out, unsigned depth) {
        space();
        if(pos == text.size() || depth > MaxDepth) fail();
        const auto c = text[pos];
        if(c == '"' || c == '\'') {
            out = quoted();
        } else if(c == '{' || c == '[') {
            ++pos;
            bool dict = c == '{';
            auto *obj = dict ? TJSCreateDictionaryObject() : TJSCreateArrayObject();
            out = tTJSVariant(obj, obj);
            obj->Release();
            tjs_int index = 0;
            const auto end = dict ? '}' : ']';
            for(;;) {
                space();
                if(take(end)) break;
                tTJSVariant item;
                if(dict) {
                    if(pos == text.size() || (text[pos] != '"' && text[pos] != '\'')) fail();
                    ttstr key = quoted();
                    space();
                    if(take('=')) take('>');
                    else if(!take(':')) fail();
                    value(item, depth + 1);
                    if(TJS_FAILED(obj->PropSet(TJS_MEMBERENSURE | TJS_IGNOREPROP,
                                               key.c_str(), nullptr, &item, obj))) fail();
                } else {
                    if(pos == text.size()) fail();
                    if(text[pos] != ',' && text[pos] != ';') value(item, depth + 1);
                    if(TJS_FAILED(obj->PropSetByNum(TJS_MEMBERENSURE, index++, &item, obj))) fail();
                }
                space();
                if(take(end)) break;
                if(!take(',') && !take(';')) fail();
            }
        } else if(text.substr(pos, 4) == u"true") {
            out = (tjs_int)1;
            pos += 4;
        } else if(text.substr(pos, 5) == u"false") {
            out = (tjs_int)0;
            pos += 5;
        } else if(text.substr(pos, 4) == u"null" || text.substr(pos, 4) == u"void") {
            out.Clear();
            pos += 4;
        } else {
            std::string number;
            while(pos < text.size() && std::u16string_view(u"0123456789+-.Ee").find(text[pos]) != text.npos)
                number += static_cast<char>(text[pos++]);
            if(number.empty()) fail();
            char *end = nullptr;
            errno = 0;
            if(number.find_first_of(".eE") == number.npos) {
                out = (tjs_int64)std::strtoll(number.c_str(), &end, 10);
            } else {
                double n = std::strtod(number.c_str(), &end);
                if(!std::isfinite(n)) fail();
                out = n;
            }
            if(errno == ERANGE || *end) fail();
        }
    }

public:
    explicit Reader(const ttstr &input) : text(input.c_str(), input.length()) {}
    void parse(tTJSVariant *result) {
        tTJSVariant parsed;
        value(parsed, 0);
        space();
        if(pos != text.size()) fail();
        if(result) *result = parsed;
    }
};

class Writer {
    std::u16string out;
    const char16_t *eol;
    unsigned depth = 0;
    void newline() {
        out += eol;
        out.append(depth, ' ');
    }
    void quote(const ttstr &s) {
        out += '"';
        for(const auto *p = s.c_str(); *p; ++p) {
            switch(*p) {
                case '\\': out += u"\\\\"; break;
                case '"': out += u"\\\""; break;
                case '\b': out += u"\\b"; break;
                case '\f': out += u"\\f"; break;
                case '\n': out += u"\\n"; break;
                case '\r': out += u"\\r"; break;
                case '\t': out += u"\\t"; break;
                default:
                    if(*p < 32) {
                        out += u"\\u00";
                        out += u"0123456789abcdef"[*p >> 4];
                        out += u"0123456789abcdef"[*p & 15];
                    } else out += *p;
            }
        }
        out += '"';
    }
    class Members : public tTJSDispatch {
        Writer &writer;
        bool first = true;
    public:
        explicit Members(Writer &w) : writer(w) {}
        tjs_error FuncCall(tjs_uint32, const tjs_char *, tjs_uint32 *,
            tTJSVariant *result, tjs_int count, tTJSVariant **args, iTJSDispatch2 *) override {
            if(count < 3) return TJS_E_BADPARAMCOUNT;
            if(!(args[1]->AsInteger() & TJS_HIDDENMEMBER)) {
                if(!first) {
                    writer.out += ',';
                    writer.newline();
                }
                first = false;
                writer.quote(*args[0]);
                writer.out += ':';
                writer.write(*args[2]);
            }
            if(result) *result = true;
            return TJS_S_OK;
        }
    };
    void write(const tTJSVariant &v) {
        if(v.Type() == tvtString) return quote(v);
        if(v.Type() == tvtInteger || v.Type() == tvtReal) {
            if(v.Type() == tvtReal && !std::isfinite(v.AsReal()))
                TVPThrowExceptionMessage(u"Non-finite JSON number");
            ttstr number(v);
            auto *p = number.c_str();
            out += (*p == '+' ? p + 1 : p);
            return;
        }
        auto *obj = v.Type() == tvtObject ? v.AsObjectNoAddRef() : nullptr;
        if(!obj) {
            out += u"null";
            return;
        }
        if(++depth > MaxDepth) TVPThrowExceptionMessage(u"JSON too deep or cyclic");
        bool array = obj->IsInstanceOf(TJS_IGNOREPROP, nullptr, nullptr, u"Array", obj) == TJS_S_TRUE;
        out += array ? '[' : '{';
        newline();
        if(array) {
            auto count = TJSGetArrayElementCount(obj);
            for(tjs_int i = 0; i < count; ++i) {
                if(i) {
                    out += ',';
                    newline();
                }
                tTJSVariant item;
                obj->PropGetByNum(TJS_IGNOREPROP, i, &item, obj);
                write(item);
            }
        } else {
            auto *cb = new Members(*this);
            tTJSVariant owner(cb);
            cb->Release();
            tTJSVariantClosure closure(cb, nullptr);
            if(TJS_FAILED(obj->EnumMembers(TJS_IGNOREPROP, &closure, obj)))
                TVPThrowExceptionMessage(u"JSON member enumeration failed");
        }
        --depth;
        newline();
        out += array ? ']' : '}';
    }
public:
    explicit Writer(bool lf) : eol(lf ? u"\n" : u"\r\n") {}
    std::u16string serialize(const tTJSVariant &v) {
        write(v);
        return std::move(out);
    }
};

struct JsonScripts {
    static tjs_error evalJSON(tTJSVariant *result, tjs_int n, tTJSVariant **args, iTJSDispatch2 *) {
        if(n < 1) return TJS_E_BADPARAMCOUNT;
        Reader(ttstr(*args[0])).parse(result);
        return TJS_S_OK;
    }
    static tjs_error evalJSONStorage(tTJSVariant *result, tjs_int n, tTJSVariant **args, iTJSDispatch2 *) {
        if(n < 1) return TJS_E_BADPARAMCOUNT;
        ttstr name(*args[0]), text;
        if(n > 1 && args[1]->AsInteger()) {
            std::unique_ptr<tTJSBinaryStream> stream(TVPCreateBinaryStreamForRead(name, u""));
            auto size = stream->GetSize();
            if(size > UINT32_MAX) TVPThrowExceptionMessage(u"JSON file too large");
            std::string data(size, '\0');
            if(size) stream->ReadBuffer(data.data(), size);
            try {
                text = ttstr(boost::locale::conv::utf_to_utf<char16_t>(data, boost::locale::conv::stop));
            } catch(const boost::locale::conv::conversion_error &) {
                TVPThrowExceptionMessage(u"Invalid UTF-8 in JSON file");
            }
        } else {
            std::unique_ptr<iTJSTextReadStream, void(*)(iTJSTextReadStream*)> stream(
                TVPCreateTextStreamForRead(name, u""), [](auto *s) { s->Destruct(); });
            stream->Read(text, 0);
        }
        Reader(text).parse(result);
        return TJS_S_OK;
    }
    static tjs_error toJSONString(tTJSVariant *result, tjs_int n, tTJSVariant **args, iTJSDispatch2 *) {
        if(n < 1) return TJS_E_BADPARAMCOUNT;
        if(result) *result = ttstr(Writer(n > 1 && args[1]->AsInteger() == 1).serialize(*args[0]));
        return TJS_S_OK;
    }
    static tjs_error saveJSON(tTJSVariant *, tjs_int n, tTJSVariant **args, iTJSDispatch2 *) {
        if(n < 2) return TJS_E_BADPARAMCOUNT;
        // Web's local code page is UTF-8 for both settings of the utf8 argument.
        auto text = Writer(n > 3 && args[3]->AsInteger() == 1).serialize(*args[1]);
        auto data = boost::locale::conv::utf_to_utf<char>(text, boost::locale::conv::stop);
        std::unique_ptr<tTJSBinaryStream> stream(TVPCreateBinaryStreamForWrite(*args[0], u""));
        stream->WriteBuffer(data.data(), data.size());
        return TJS_S_OK;
    }
};
} // namespace

NCB_ATTACH_CLASS(JsonScripts, Scripts) {
    RawCallback("evalJSON", &JsonScripts::evalJSON, TJS_STATICMEMBER);
    RawCallback("evalJSONStorage", &JsonScripts::evalJSONStorage, TJS_STATICMEMBER);
    RawCallback("toJSONString", &JsonScripts::toJSONString, TJS_STATICMEMBER);
    RawCallback("saveJSON", &JsonScripts::saveJSON, TJS_STATICMEMBER);
}
