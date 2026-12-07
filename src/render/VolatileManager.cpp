#include "rr3/render/VolatileManager.hpp"

#include <utility>

namespace rr3::render {

// Guarda gestor y handler, deja la palabra con solo el bit 31 y se anade al gestor.
VolatileObject::VolatileObject(VolatileManager& manager, VolatileHandler* handler) : manager_(manager), handler_(handler) {
    manager_.registerObject(*this);
}

// Se da de baja del gestor al destruirse.
VolatileObject::~VolatileObject() { manager_.unregisterObject(*this); }

// Anade el objeto al final del vector y escribe su posicion en los bits bajos de la palabra, conservando el bit 31.
void VolatileManager::registerObject(VolatileObject& object) {
    std::lock_guard<std::mutex> lock(mutex_);
    objects_.push_back(&object);
    object.word_ = static_cast<std::uint32_t>(objects_.size() - 1) | (object.word_ & VolatileObject::kValidBit);
}

// Baja por intercambio: el ultimo objeto ocupa el hueco del que se va (y recibe su posicion) y se recorta el vector.
void VolatileManager::unregisterObject(VolatileObject& object) {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::size_t pos = object.index();
    if (pos < objects_.size()) {
        if (pos != objects_.size() - 1) {
            std::swap(objects_[pos], objects_.back());
            VolatileObject* moved = objects_[pos];
            moved->word_ = static_cast<std::uint32_t>(pos) | (moved->word_ & VolatileObject::kValidBit);
        }
        objects_.pop_back();
    }
}

std::uint32_t VolatileManager::objectCount() {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<std::uint32_t>(objects_.size());
}

// Un objeto es invalido cuando su bit 31 esta apagado.
std::uint32_t VolatileManager::invalidObjectCount() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::uint32_t n = 0;
    for (const VolatileObject* o : objects_) n += o->isValid() ? 0u : 1u;
    return n;
}

// Pierde el contexto: borra la lista de handlers pendientes y pregunta a cada objeto si queda invalido.
void VolatileManager::invalidateAllObjects() {
    handlers_.clear();
    cursorValid_ = false;
    handlersRun_ = 0;
    std::lock_guard<std::mutex> lock(mutex_);
    for (std::size_t i = 0; i < objects_.size(); ++i) {
        if (objects_[i]->invalidate()) objects_[i]->word_ &= ~VolatileObject::kValidBit;
    }
}

// Reconstruye el conjunto de handlers a partir de los objetos que estan invalidos y tienen handler.
void VolatileManager::collectHandlers() {
    handlers_.clear();
    cursorValid_ = false;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const VolatileObject* o : objects_) {
        if (!o->isValid() && o->handler() != nullptr) handlers_.insert(o->handler());
    }
}

// Llama a cada handler una sola vez (aunque tenga varios objetos invalidos).
void VolatileManager::handleAllObjects() {
    collectHandlers();
    for (VolatileHandler* h : handlers_) h->handleVolatile();
}

// Empieza una tanda por pasos: reune los handlers y llama al primero. false si no hay ninguno.
bool VolatileManager::runFirstHandler() {
    collectHandlers();
    handlersRun_ = 0;
    cursor_ = handlers_.begin();
    cursorValid_ = true;
    if (cursor_ == handlers_.end()) return false;
    (*cursor_)->handleVolatile();
    ++handlersRun_;
    return true;
}

// Llama al siguiente handler de la tanda. false cuando ya no quedan (o no se empezo).
bool VolatileManager::runNextHandler() {
    if (!cursorValid_ || cursor_ == handlers_.end()) return false;
    ++cursor_;
    if (cursor_ == handlers_.end()) return false;
    (*cursor_)->handleVolatile();
    ++handlersRun_;
    return true;
}

}  // namespace rr3::render
