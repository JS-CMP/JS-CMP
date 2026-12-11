#ifndef DELETE_HPP
#define DELETE_HPP

#include "SyntaxSmith.hpp"

#include <internals/Object.hpp>
#include <types/JsAny.hpp>
#include <utils/Convert.hpp>

inline JS::Any deleteFunction(const JS::Any& a) {
    return JS::Any(false);
}

inline JS::Any delProperty(const JS::Any& obj, const JS::Any& prop) {
    try {
        auto sharedObj = std::get<std::shared_ptr<JS::InternalObject>>(obj.getValue());
        return JS::Any(sharedObj->deleteProperty(JS::CONVERT::ToString(prop)));
    } catch (...) {
        return JS::Any(false);
    }
}

CREATE_ONE_SIDE_OPERATOR(del, deleteFunction)
#define del delClass() >

#endif // DELETE_HPP
