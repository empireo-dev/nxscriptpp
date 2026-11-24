std::string PycLong::repr(PycModule* mod) const
{
    // nxscriptpp: keep legacy int64 distinct from explicit arbitrary-size longs.
    if (type() == TYPE_INT64) return nxscriptpp_pycdc::legacy_int64(m_value);
    return nxscriptpp_pycdc::long_integer(m_value, m_size < 0, mod->verCompare(3, 0) < 0);
}

