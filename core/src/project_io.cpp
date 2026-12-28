#include "panorama/project_io.hpp"
#include "panorama/geometry.hpp"
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <map>
#include <limits>

namespace pf { namespace {
struct Json {
    using Array=std::vector<Json>; using Object=std::map<std::string,Json>;
    std::variant<std::nullptr_t,bool,double,std::string,Array,Object> value;
    const Object& object() const { return std::get<Object>(value); }
    const Array& array() const { return std::get<Array>(value); }
    double number() const { return std::get<double>(value); }
    const std::string& string() const { return std::get<std::string>(value); }
    bool boolean() const { return std::get<bool>(value); }
};
class Parser {
public:
    explicit Parser(std::string_view s):s_(s){}
    Json parse(){ skip(); auto v=parseValue(); skip(); if(p_!=s_.size()) fail("Trailing characters"); return v; }
private:
    std::string_view s_; std::size_t p_{0};
    [[noreturn]] void fail(const char* m) const { throw std::runtime_error(std::string(m)+" at byte "+std::to_string(p_)); }
    void skip(){ while(p_<s_.size() && std::isspace(static_cast<unsigned char>(s_[p_]))) ++p_; }
    bool take(char c){ skip(); if(p_<s_.size()&&s_[p_]==c){++p_;return true;} return false; }
    Json parseValue(){ skip(); if(p_>=s_.size()) fail("Unexpected end"); char c=s_[p_];
        if(c=='{') return parseObject();
        if(c=='[') return parseArray();
        if(c=='\"') return Json{parseString()};
        if(c=='t'&&s_.substr(p_,4)=="true"){p_+=4;return Json{true};}
        if(c=='f'&&s_.substr(p_,5)=="false"){p_+=5;return Json{false};}
        if(c=='n'&&s_.substr(p_,4)=="null"){p_+=4;return Json{nullptr};}
        return Json{parseNumber()};
    }
    unsigned hex4(){ unsigned value=0; for(int i=0;i<4;++i){if(p_>=s_.size())fail("Incomplete unicode escape");char c=s_[p_++];value<<=4;if(c>='0'&&c<='9')value|=static_cast<unsigned>(c-'0');else if(c>='a'&&c<='f')value|=static_cast<unsigned>(c-'a'+10);else if(c>='A'&&c<='F')value|=static_cast<unsigned>(c-'A'+10);else fail("Invalid unicode escape");}return value;}
    static void appendUtf8(std::string& out,unsigned cp){if(cp<=0x7F)out+=static_cast<char>(cp);else if(cp<=0x7FF){out+=static_cast<char>(0xC0|(cp>>6));out+=static_cast<char>(0x80|(cp&0x3F));}else if(cp<=0xFFFF){out+=static_cast<char>(0xE0|(cp>>12));out+=static_cast<char>(0x80|((cp>>6)&0x3F));out+=static_cast<char>(0x80|(cp&0x3F));}else{out+=static_cast<char>(0xF0|(cp>>18));out+=static_cast<char>(0x80|((cp>>12)&0x3F));out+=static_cast<char>(0x80|((cp>>6)&0x3F));out+=static_cast<char>(0x80|(cp&0x3F));}}
    std::string parseString(){ if(!take('\"')) fail("Expected string"); std::string out;
        while(p_<s_.size()){ char c=s_[p_++]; if(c=='\"') return out; if(static_cast<unsigned char>(c)<0x20) fail("Control character in string");
            if(c!='\\'){out+=c;continue;} if(p_>=s_.size()) fail("Invalid escape"); char e=s_[p_++];
            switch(e){case '\"':out+='\"';break;case '\\':out+='\\';break;case '/':out+='/';break;case 'b':out+='\b';break;case 'f':out+='\f';break;case 'n':out+='\n';break;case 'r':out+='\r';break;case 't':out+='\t';break;
              case 'u': { unsigned cp=hex4(); if(cp>=0xD800&&cp<=0xDBFF){ if(p_+2>s_.size()||s_[p_]!='\\'||s_[p_+1]!='u')fail("Missing low surrogate");p_+=2;unsigned low=hex4();if(low<0xDC00||low>0xDFFF)fail("Invalid low surrogate");cp=0x10000+((cp-0xD800)<<10)+(low-0xDC00);} else if(cp>=0xDC00&&cp<=0xDFFF)fail("Unexpected low surrogate"); appendUtf8(out,cp); break; }
              default: fail("Invalid string escape");}}
        fail("Unterminated string");
    }
    double parseNumber(){ const auto start=p_; if(p_<s_.size()&&s_[p_]=='-')++p_; while(p_<s_.size()&&std::isdigit(static_cast<unsigned char>(s_[p_])))++p_;
        if(p_<s_.size()&&s_[p_]=='.'){++p_;while(p_<s_.size()&&std::isdigit(static_cast<unsigned char>(s_[p_])))++p_;}
        if(p_<s_.size()&&(s_[p_]=='e'||s_[p_]=='E')){++p_;if(p_<s_.size()&&(s_[p_]=='+'||s_[p_]=='-'))++p_;while(p_<s_.size()&&std::isdigit(static_cast<unsigned char>(s_[p_])))++p_;}
        if(start==p_) fail("Expected number");
        std::string n(s_.substr(start,p_-start));
        std::size_t used=0;
        double v=std::stod(n,&used);
        if(used!=n.size()||!std::isfinite(v)) fail("Invalid number");
        return v;
    }
    Json parseArray(){take('[');Json::Array a;if(take(']'))return Json{a};do{a.push_back(parseValue());}while(take(','));if(!take(']'))fail("Expected ]");return Json{a};}
    Json parseObject(){take('{');Json::Object o;if(take('}'))return Json{o};do{skip();if(p_>=s_.size()||s_[p_]!='\"')fail("Expected object key");auto k=parseString();if(!take(':'))fail("Expected :");if(!o.emplace(k,parseValue()).second)fail("Duplicate key");}while(take(','));if(!take('}'))fail("Expected }");return Json{o};}
};
void quoted(std::ostringstream& o,const std::string& s){o<<'\"';for(unsigned char c:s){switch(c){case '\"':o<<"\\\"";break;case '\\':o<<"\\\\";break;case '\n':o<<"\\n";break;case '\r':o<<"\\r";break;case '\t':o<<"\\t";break;default:if(c<0x20){const char* h="0123456789abcdef";o<<"\\u00"<<h[(c>>4)&15]<<h[c&15];}else o<<c;}}o<<'\"';}
const Json& at(const Json::Object&o,const char*k){auto i=o.find(k);if(i==o.end())throw std::runtime_error(std::string("Missing field: ")+k);return i->second;}
double num(const Json::Object&o,const char*k){return at(o,k).number();}
std::string str(const Json::Object&o,const char*k){return at(o,k).string();}
bool boolean(const Json::Object&o,const char*k){return at(o,k).boolean();}
int integer(double d,const char*k){if(std::floor(d)!=d||d<std::numeric_limits<int>::min()||d>std::numeric_limits<int>::max())throw std::runtime_error(std::string("Invalid integer: ")+k);return static_cast<int>(d);}
void validateForSerialization(const PanoramaProject& p) {
    if(p.schemaVersion!=1) throw std::runtime_error("Unsupported project schema version");
    if(p.id.empty()) throw std::runtime_error("Project id cannot be empty");
    if(static_cast<unsigned>(p.layout)>2u||static_cast<unsigned>(p.preferredProjection)>2u)
        throw std::runtime_error("Invalid layout or projection enum");
    const auto& c=p.finalCrop;
    if(!std::isfinite(c.x)||!std::isfinite(c.y)||!std::isfinite(c.width)||!std::isfinite(c.height)||c.x<0||c.y<0||c.width<=0||c.height<=0||c.x+c.width>1.0+1e-12||c.y+c.height>1.0+1e-12)
        throw std::runtime_error("Invalid final crop rectangle");
    if(p.images.empty()) throw std::runtime_error("Project contains no images");
    std::map<std::string,bool> ids;
    for(const auto& image:p.images) {
        if(image.id.empty()||image.sourceUri.empty()) throw std::runtime_error("Image id and source URI cannot be empty");
        if(!ids.emplace(image.id,true).second) throw std::runtime_error("Duplicate image id: "+image.id);
        if(!isValidImage(image)) throw std::runtime_error("Project contains an invalid image layer");
    }
}
}
std::string serializeProject(const PanoramaProject& p){
    validateForSerialization(p);
    std::ostringstream o;o<<std::setprecision(17)<<"{\"schemaVersion\":"<<p.schemaVersion<<",\"id\":";quoted(o,p.id);
    o<<",\"layout\":"<<static_cast<int>(p.layout)<<",\"preferredProjection\":"<<static_cast<int>(p.preferredProjection)
     <<",\"autoCrop\":"<<(p.autoCrop?"true":"false")<<",\"finalCrop\":{"<<"\"x\":"<<p.finalCrop.x<<",\"y\":"<<p.finalCrop.y<<",\"width\":"<<p.finalCrop.width<<",\"height\":"<<p.finalCrop.height<<"},\"images\":[";
    for(std::size_t i=0;i<p.images.size();++i){const auto& im=p.images[i];if(i)o<<',';o<<"{\"id\":";quoted(o,im.id);o<<",\"sourceUri\":";quoted(o,im.sourceUri);
      o<<",\"width\":"<<im.sourceSize.width<<",\"height\":"<<im.sourceSize.height<<",\"offsetX\":"<<im.transform.offsetX<<",\"offsetY\":"<<im.transform.offsetY
       <<",\"scaleX\":"<<im.transform.scaleX<<",\"scaleY\":"<<im.transform.scaleY<<",\"rotationDegrees\":"<<im.transform.rotationDegrees
       <<",\"registration\":[";for(int j=0;j<9;++j){if(j)o<<',';o<<im.transform.registration.v[j];}
      o<<"],\"crop\":["<<im.crop.left<<','<<im.crop.top<<','<<im.crop.right<<','<<im.crop.bottom<<"],\"zOrder\":"<<im.zOrder<<",\"opacity\":"<<im.opacity<<",\"visible\":"<<(im.visible?"true":"false")<<'}';}
    o<<"]}";return o.str();
}
ProjectIoResult deserializeProject(std::string_view text){ProjectIoResult r;try{const auto root=Parser(text).parse();const auto&o=root.object();
    const auto version=num(o,"schemaVersion");if(version!=1.0)throw std::runtime_error("Unsupported project schema version");r.project.schemaVersion=1;
    r.project.id=str(o,"id");const int layout=integer(num(o,"layout"),"layout"),projection=integer(num(o,"preferredProjection"),"preferredProjection");
    if(layout<0||layout>2||projection<0||projection>2) throw std::runtime_error("Invalid layout or projection enum");
    r.project.layout=static_cast<LayoutType>(layout);
    r.project.preferredProjection=static_cast<ProjectionType>(projection);
    r.project.autoCrop=boolean(o,"autoCrop");
    const auto&fc=at(o,"finalCrop").object();r.project.finalCrop={num(fc,"x"),num(fc,"y"),num(fc,"width"),num(fc,"height")};
    const auto& finalCrop=r.project.finalCrop;
    if(!std::isfinite(finalCrop.x)||!std::isfinite(finalCrop.y)||!std::isfinite(finalCrop.width)||!std::isfinite(finalCrop.height)||
       finalCrop.x<0||finalCrop.y<0||finalCrop.width<=0||finalCrop.height<=0||
       finalCrop.x+finalCrop.width>1.0+1e-12||finalCrop.y+finalCrop.height>1.0+1e-12)
        throw std::runtime_error("Invalid final crop rectangle");
    std::map<std::string,bool> imageIds;
    for(const auto&v:at(o,"images").array()){const auto&x=v.object();PanoramaImage im;im.id=str(x,"id");im.sourceUri=str(x,"sourceUri");im.sourceSize={integer(num(x,"width"),"width"),integer(num(x,"height"),"height")};
      im.transform.offsetX=num(x,"offsetX");im.transform.offsetY=num(x,"offsetY");im.transform.scaleX=num(x,"scaleX");im.transform.scaleY=num(x,"scaleY");im.transform.rotationDegrees=num(x,"rotationDegrees");
      const auto&mat=at(x,"registration").array();if(mat.size()!=9)throw std::runtime_error("Registration matrix must contain 9 values");for(std::size_t i=0;i<9;++i)im.transform.registration.v[i]=mat[i].number();
      const auto&crop=at(x,"crop").array();if(crop.size()!=4)throw std::runtime_error("Crop must contain 4 values");im.crop={crop[0].number(),crop[1].number(),crop[2].number(),crop[3].number()};
      im.zOrder=integer(num(x,"zOrder"),"zOrder");im.opacity=num(x,"opacity");im.visible=boolean(x,"visible");
      if(im.id.empty()||im.sourceUri.empty())throw std::runtime_error("Image id and source URI cannot be empty");
      if(!imageIds.emplace(im.id,true).second)throw std::runtime_error("Duplicate image id: "+im.id);
      if(!isValidImage(im))throw std::runtime_error("Project contains an invalid image layer");
      r.project.images.push_back(std::move(im));}
    if(r.project.images.empty()) throw std::runtime_error("Project contains no images");
    if(r.project.id.empty()) throw std::runtime_error("Project id cannot be empty");
    r.success=true;r.diagnostic="Project loaded";
  }catch(const std::exception&e){r.diagnostic=e.what();}return r;
}
} // namespace pf
