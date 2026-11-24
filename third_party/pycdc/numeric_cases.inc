    // nxscriptpp: lossless numeric rendering, including legacy marshal forms.
    case PycObject::TYPE_INT:
        pyc_output << nxscriptpp_pycdc::integer(obj.cast<PycInt>()->value());
        break;
    case PycObject::TYPE_INT64:
    case PycObject::TYPE_LONG:
        pyc_output << obj.cast<PycLong>()->repr(mod);
        break;
    case PycObject::TYPE_FLOAT:
        pyc_output << nxscriptpp_pycdc::real(nxscriptpp_pycdc::parse_float(obj.cast<PycFloat>()->value()));
        break;
    case PycObject::TYPE_COMPLEX:
        pyc_output << nxscriptpp_pycdc::complex(
            nxscriptpp_pycdc::parse_float(obj.cast<PycComplex>()->value()),
            nxscriptpp_pycdc::parse_float(obj.cast<PycComplex>()->imag()));
        break;
    case PycObject::TYPE_BINARY_FLOAT:
        pyc_output << nxscriptpp_pycdc::real(obj.cast<PycCFloat>()->value());
        break;
    case PycObject::TYPE_BINARY_COMPLEX:
        pyc_output << nxscriptpp_pycdc::complex(obj.cast<PycCComplex>()->value(), obj.cast<PycCComplex>()->imag());
        break;
