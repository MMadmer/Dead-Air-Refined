#include "stdafx.h"

#include "xrCore/_quaternion.h"
#include "xrCore/_matrix.h"

#define TRACE_QZERO_TOLERANCE 0.1f

Fquaternion& Fquaternion::set(const Fmatrix& M)
{
	float s{};

	float trace = M.i.x + M.j.y + M.k.z;
	if (trace > 0.0f)
	{
		s = _sqrt(trace + 1.0f);
		w = s * 0.5f;
		s = 0.5f / s;

		x = (M.k.y - M.j.z) * s;
		y = (M.i.z - M.k.x) * s;
		z = (M.j.x - M.i.y) * s;
	}
	else
	{
		int biggest;
		enum { A, E, I };
		if (M.i.x > M.j.y)
		{
			if (M.k.z > M.i.x)
				biggest = I;
			else
				biggest = A;
		}
		else
		{
			if (M.k.z > M.i.x)
				biggest = I;
			else
				biggest = E;
		}

		// in the unusual case the original trace fails to produce a good sqrt, try others...
		switch (biggest)
		{
		case A:
			s = _sqrt(M.i.x - (M.j.y + M.k.z) + 1.0f);
			if (s > TRACE_QZERO_TOLERANCE)
			{
				x = s * 0.5f;
				s = 0.5f / s;
				w = (M.k.y - M.j.z) * s;
				y = (M.i.y + M.j.x) * s;
				z = (M.i.z + M.k.x) * s;
				break;
			}
			// I
			s = _sqrt(M.k.z - (M.i.x + M.j.y) + 1.0f);
			if (s > TRACE_QZERO_TOLERANCE)
			{
				z = s * 0.5f;
				s = 0.5f / s;
				w = (M.j.x - M.i.y) * s;
				x = (M.k.x + M.i.z) * s;
				y = (M.k.y + M.j.z) * s;
				break;
			}
			// E
			s = _sqrt(M.j.y - (M.k.z + M.i.x) + 1.0f);
			if (s > TRACE_QZERO_TOLERANCE)
			{
				y = s * 0.5f;
				s = 0.5f / s;
				w = (M.i.z - M.k.x) * s;
				z = (M.j.z + M.k.y) * s;
				x = (M.j.x + M.i.y) * s;
				break;
			}
			break;
		case E:
			s = _sqrt(M.j.y - (M.k.z + M.i.x) + 1.0f);
			if (s > TRACE_QZERO_TOLERANCE)
			{
				y = s * 0.5f;
				s = 0.5f / s;
				w = (M.i.z - M.k.x) * s;
				z = (M.j.z + M.k.y) * s;
				x = (M.j.x + M.i.y) * s;
				break;
			}
			// I
			s = _sqrt(M.k.z - (M.i.x + M.j.y) + 1.0f);
			if (s > TRACE_QZERO_TOLERANCE)
			{
				z = s * 0.5f;
				s = 0.5f / s;
				w = (M.j.x - M.i.y) * s;
				x = (M.k.x + M.i.z) * s;
				y = (M.k.y + M.j.z) * s;
				break;
			}
			// A
			s = _sqrt(M.i.x - (M.j.y + M.k.z) + 1.0f);
			if (s > TRACE_QZERO_TOLERANCE)
			{
				x = s * 0.5f;
				s = 0.5f / s;
				w = (M.k.y - M.j.z) * s;
				y = (M.i.y + M.j.x) * s;
				z = (M.i.z + M.k.x) * s;
				break;
			}
			break;
		case I:
			s = _sqrt(M.k.z - (M.i.x + M.j.y) + 1.0f);
			if (s > TRACE_QZERO_TOLERANCE)
			{
				z = s * 0.5f;
				s = 0.5f / s;
				w = (M.j.x - M.i.y) * s;
				x = (M.k.x + M.i.z) * s;
				y = (M.k.y + M.j.z) * s;
				break;
			}
			// A
			s = _sqrt(M.i.x - (M.j.y + M.k.z) + 1.0f);
			if (s > TRACE_QZERO_TOLERANCE)
			{
				x = s * 0.5f;
				s = 0.5f / s;
				w = (M.k.y - M.j.z) * s;
				y = (M.i.y + M.j.x) * s;
				z = (M.i.z + M.k.x) * s;
				break;
			}
			// E
			s = _sqrt(M.j.y - (M.k.z + M.i.x) + 1.0f);
			if (s > TRACE_QZERO_TOLERANCE)
			{
				y = s * 0.5f;
				s = 0.5f / s;
				w = (M.i.z - M.k.x) * s;
				z = (M.j.z + M.k.y) * s;
				x = (M.j.x + M.i.y) * s;
				break;
			}
			break;
		}
	}
	return *this;
}

//////////////////////////////////////////////////////////////////
// quaternion non-member functions
