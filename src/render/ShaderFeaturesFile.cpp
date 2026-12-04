#include "rr3/render/ShaderFeaturesFile.hpp"

#include <array>
#include <memory>
#include <utility>

namespace rr3::render {

// Cifra o descifra un archivo .feats (RC4 es simetrico: la misma operacion hace las dos cosas). Se inicializa la S-box con la clave de
// 8 bytes, se descartan los primeros 133 bytes del flujo de clave y el resto se combina con XOR con los datos.
std::vector<std::uint8_t> cryptFeaturesFile(const std::vector<std::uint8_t>& data) {
    std::array<std::uint8_t, 256> s;
    for (std::size_t i = 0; i < 256; ++i) s[i] = static_cast<std::uint8_t>(i);
    std::uint8_t j = 0;
    for (std::size_t i = 0; i < 256; ++i) {
        j = static_cast<std::uint8_t>(j + s[i] + kFeaturesRc4Key[i % sizeof(kFeaturesRc4Key)]);
        std::swap(s[i], s[j]);
    }
    std::uint8_t i = 0;
    j = 0;
    std::vector<std::uint8_t> out(data.size());
    for (std::size_t n = 0; n < kFeaturesRc4Drop + data.size(); ++n) {
        i = static_cast<std::uint8_t>(i + 1);
        j = static_cast<std::uint8_t>(j + s[i]);
        std::swap(s[i], s[j]);
        const std::uint8_t k = s[static_cast<std::uint8_t>(s[i] + s[j])];
        if (n >= kFeaturesRc4Drop) out[n - kFeaturesRc4Drop] = static_cast<std::uint8_t>(data[n - kFeaturesRc4Drop] ^ k);
    }
    return out;
}

namespace {

// Nodo del mini arbol XML: nombre del elemento, atributos, primer texto que no sea solo blancos (lo que devolveria child_value) y
// los elementos hijos.
struct Node {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attrs;
    std::string text;  // primer fragmento de texto que no sea solo blancos (child_value)
    std::vector<std::unique_ptr<Node>> children;
    const Node* child(const std::string& n) const {
        for (const auto& c : children) {
            if (c->name == n) return c.get();
        }
        return nullptr;
    }
    std::string attr(const std::string& n) const {
        for (const auto& a : attrs) {
            if (a.first == n) return a.second;
        }
        return {};
    }
};

// Verdadero para espacio, tabulador, retorno de carro y salto de linea.
bool isBlank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// Devuelve la descripcion del error o "" si todo bien. `root` es un nodo sin nombre que contiene los elementos de primer nivel.
// Lee el XML y construye el arbol dentro de `root`. Reconoce elementos (con atributos entre comillas simples o dobles y cierre
// propio "/>"), texto, comentarios y declaraciones <?...?>. Devuelve "" si todo va bien o el texto del primer error (por ejemplo
// "Start-end tags mismatch").
std::string parseNodes(const std::string& x, Node& root) {
    std::vector<Node*> stack{&root};
    std::size_t p = 0;
    while (p < x.size()) {
        if (x[p] != '<') {
            const std::size_t end = x.find('<', p);
            const std::string t = x.substr(p, end == std::string::npos ? std::string::npos : end - p);
            bool blank = true;
            for (char c : t) blank = blank && isBlank(c);
            if (!blank && stack.back()->text.empty()) stack.back()->text = t;
            if (end == std::string::npos) break;
            p = end;
            continue;
        }
        if (x.compare(p, 4, "<!--") == 0) {
            const std::size_t e = x.find("-->", p + 4);
            if (e == std::string::npos) return "Error parsing comment";
            p = e + 3;
        } else if (x.compare(p, 2, "<?") == 0) {
            const std::size_t e = x.find("?>", p + 2);
            if (e == std::string::npos) return "Error parsing document declaration/processing instruction";
            p = e + 2;
        } else if (x.compare(p, 2, "</") == 0) {
            const std::size_t e = x.find('>', p);
            if (e == std::string::npos) return "Error parsing end element tag";
            std::string n = x.substr(p + 2, e - p - 2);
            while (!n.empty() && isBlank(n.back())) n.pop_back();
            if (stack.size() < 2 || stack.back()->name != n) return "Start-end tags mismatch";
            stack.pop_back();
            p = e + 1;
        } else {
            std::size_t q = p + 1;
            const std::size_t nameStart = q;
            while (q < x.size() && !isBlank(x[q]) && x[q] != '>' && x[q] != '/') ++q;
            if (q == nameStart) return "Error parsing element name";
            auto node = std::make_unique<Node>();
            node->name = x.substr(nameStart, q - nameStart);
            bool selfClose = false;
            for (;;) {
                while (q < x.size() && isBlank(x[q])) ++q;
                if (q >= x.size()) return "Error parsing start element tag";
                if (x[q] == '>') {
                    ++q;
                    break;
                }
                if (x[q] == '/' && q + 1 < x.size() && x[q + 1] == '>') {
                    selfClose = true;
                    q += 2;
                    break;
                }
                const std::size_t attrStart = q;
                while (q < x.size() && x[q] != '=' && !isBlank(x[q]) && x[q] != '>') ++q;
                const std::string attrName = x.substr(attrStart, q - attrStart);
                while (q < x.size() && isBlank(x[q])) ++q;
                if (q >= x.size() || x[q] != '=' || attrName.empty()) return "Error parsing attribute";
                ++q;
                while (q < x.size() && isBlank(x[q])) ++q;
                if (q >= x.size() || (x[q] != '"' && x[q] != '\'')) return "Error parsing attribute value";
                const char quote = x[q++];
                const std::size_t valueEnd = x.find(quote, q);
                if (valueEnd == std::string::npos) return "Error parsing attribute value";
                node->attrs.emplace_back(attrName, x.substr(q, valueEnd - q));
                q = valueEnd + 1;
            }
            Node* raw = node.get();
            stack.back()->children.push_back(std::move(node));
            if (!selfClose) stack.push_back(raw);
            p = q;
        }
    }
    if (stack.size() != 1) return "Start-end tags mismatch";
    return {};
}

}  // namespace

// Interpreta un archivo de features ya descifrado: busca <ShaderFeatures>/<Device name=...> y devuelve el nombre del dispositivo y la
// lista ordenada de textos de <Key> y <Value>, o el error si el XML esta mal formado.
FeaturesParseResult parseFeaturesXml(const std::string& xml) {
    FeaturesParseResult r;
    Node root;
    r.error = parseNodes(xml, root);
    if (!r.error.empty()) return r;
    r.wellFormed = true;
    const Node* features = root.child("ShaderFeatures");
    const Node* device = features ? features->child("Device") : nullptr;
    FeaturesDevice d;
    if (device) {
        d.name = device->attr("name");
        for (const auto& c : device->children) {
            if (c->name == "Key") {
                d.items.emplace_back(true, c->text);
            } else if (c->name == "Value") {
                d.items.emplace_back(false, c->text);
            }
        }
    }
    r.device = std::move(d);  // sin <Device> el original sigue con nombre vacio ("corrupto"); aqui igual
    return r;
}

}  // namespace rr3::render
