#include "types/objects/Error/JsRangeError.hpp"
#include "types/objects/Function/JsFunction.hpp"
#include "types/objects/JsNumber.hpp"

#include <iomanip>
#include <sstream>
#include <utils/Convert.hpp>

JS::Any JS::Number::toString(const JS::Any& thisArg, const JS::Any& args) {
    // TODO: make the real func
    return JS::Any(JS::CONVERT::ToString(std::get<double>(std::get<std::shared_ptr<JS::InternalObject>>(thisArg.getValue())->primitiveValue)));
}

JS::Any JS::Number::toLocaleString(const JS::Any& thisArg, const JS::Any& args) {
    throw std::runtime_error("not implemented");
}

JS::Any JS::Number::valueOf(const JS::Any& thisArg, const JS::Any& args) {
    throw std::runtime_error("not implemented");
}

JS::Any JS::Number::toFixed(const JS::Any& thisArg, const JS::Any& args) {
    double value = std::get<double>(std::get<std::shared_ptr<JS::InternalObject>>(thisArg.getValue())->primitiveValue);
    int digits = JS::CONVERT::ToInteger(args[u"0"]);

    if (digits < 0 || digits > 20) {
        throw JS::Any(JS::InternalObject::create<JS::RangeError>(JS::Any(u"toFixed() digits argument must be between 0 and 20")));
    }

    if (std::isnan(value)) {
        return JS::Any(u"NaN");
    }

    std::ostringstream ss;
    ss << std::fixed << std::setprecision(digits) << value;
    std::string result = ss.str();

    if (result.substr(0, 2) == "-0") {
        result = result.substr(1);
    }

    return JS::Any(JS::CONVERT::ToUtf16(result));
}

JS::Any JS::Number::toExponential(const JS::Any& thisArg, const JS::Any& args) {
    throw std::runtime_error("not implemented");
}

JS::Any JS::Number::toPrecision(const JS::Any& thisArg, const JS::Any& args) {
    throw std::runtime_error("not implemented");
}
