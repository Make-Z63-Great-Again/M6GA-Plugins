"""Synthetic time-base, video and rotation checks. No camera or physical calibration."""
import math
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import gyro_calibrate as gc
import gyro_video as video
from gyro_sync import align


try:
    FFMPEG = video.ffmpeg_path()
except ValueError:
    FFMPEG = None


class Motion(unittest.TestCase):
    def test_rotation_with_outliers(self):
        # Simulate projected rays rotating about all three axes.
        expected = [.002, -.004, .006]
        cx,cy,f = 320,240,800
        vectors = []
        for u in range(20,640,40):
            for v in range(20,480,40):
                x,y=(u-cx)/f,(v-cy)/f
                a,b,c = expected
                dx = f*(-a*x*y + b*(1+x*x)-c*y)
                dy = f*(-a*(1+y*y) + b*x*y+c*x)
                vectors.append((dx,dy,u-dx/2,v-dy/2))
        vectors.extend([(55,32,88,99)]*20)
        result, n, err = video.fit_rotation(vectors,640,480,f)
        self.assertLess(err,1e-6)
        self.assertEqual(n,192)
        for a,b in zip(result,expected):
            self.assertAlmostEqual(a,b,places=8)
        for bad in ([],[(0,0,cx,cy)]*40,[(1,math.inf,cx,cy)]*20):
            with self.assertRaises(ValueError):
                video.fit_rotation(bad,640,480,f)

    def test_autosync(self):
        # Independent analytical yaw integral with an intentionally non-periodic motion.
        times = [i/1000 for i in range(6501)]
        rows = [(0,round(2000*(math.sin(19*t)+math.cos(37*t)+math.sin(10*t*t))),0,0,0,0)
                for t in times]
        clip = gc.Clip(list(range(len(rows))),rows,1000,"30",1,2,0,{})
        profile = dict(schema="m6ga.gyro/v1", mode=clip.mode,
                       axes={a:dict(channel=i+1,bias=0,rad_s_per_count=.0001,still_sigma_rad_s=0)
                             for i,a in enumerate("XYZ")},
                       holdout_max_fraction=dict.fromkeys("XYZ",0))
        pts = [i/30 for i in range(190)]
        def w(t):
            return .2*(math.sin(19*t)+math.cos(37*t)+math.sin(10*t*t))
        obs = []
        for a,b in zip(pts,pts[1:]):
            start = (a+.044)/1.0004
            dt = (b-a)/1.0004/200
            obs.append([0,dt*sum(w(start+(i+.5)*dt) for i in range(200)),0])
        anchors,stats = align(clip,profile,"XYZ",pts,obs,.10)
        self.assertEqual(len(anchors),4)
        self.assertLess(abs(stats["offset_s"]+.044),.0005)
        self.assertLess(abs(stats["drift_ppm"]-400),70)
        for bad in ([[0,0,0]]*len(obs),[[0,.02,0]]*len(obs)):
            with self.assertRaises(ValueError):
                align(clip,profile,"XYZ",pts,bad,.10)

    def test_pts(self):
        header = "#tb 0: 1/30000\n#dimensions 0: 1280x720\n"
        for pts,fps in (([7,2009,1008],"30000/1001"),([7,2009,1009],None),([7,7,7],None)):
            with patch.object(video,"ffmpeg",return_value=header+"".join(f"0,0,{t},1\n" for t in pts)):
                if len(set(pts)) != len(pts):
                    with self.assertRaises(ValueError):
                        video.timeline(Path("test.mov"))
                else:
                    track = video.timeline(Path("test.mov"))
                    self.assertEqual(track["fps"],fps)
                    self.assertEqual(track["first_pts"],7)
                    self.assertEqual(track["pts_s"][0],0.)

    @unittest.skipUnless(FFMPEG,"needs ffmpeg with vidstabdetect")
    def test_video(self):
        with tempfile.TemporaryDirectory() as tmp:
            movie = Path(tmp)/"movement.MOV"
            gcsv = Path(tmp)/"aligned.gcsv"
            # Known image shift (-8, -2) px per frame. Compare with a doubled body rate.
            source = ("nullsrc=s=800x600:r=30,geq=lum='random(1)*255':cb=128:cr=128,"
                      "trim=end_frame=1,loop=loop=10:size=1:start=0,crop=640:480:8*n:2*n")
            subprocess.run([FFMPEG,"-v","error","-f","lavfi","-i",source,"-frames:v","6",
                            "-c:v","libx264","-threads","2",str(movie)],check=True)
            gcsv.write_text("GYROFLOW IMU LOG\nid,M6GA_Z63_R4\norientation,XYZ\ntscale,0.01\ngscale,1\n"
                            "t,gx,gy,gz\n"+"".join(f"{i},-0.075,0.3,0\n" for i in range(20)))
            track = video.timeline(movie)
            result = video.compare(movie,track,gcsv,1600,"XYZ","mixed")
            self.assertFalse(result["actuator_telemetry"])
            self.assertEqual(len(result["intervals"]),5)
            for item in result["intervals"]:
                for field in ("visible","difference"):
                    self.assertAlmostEqual(item[field][0],-2/1600,delta=.00008)
                    self.assertAlmostEqual(item[field][1],8/1600,delta=.00015)
            with self.assertRaises(ValueError):
                video.gyro_integral(gcsv,"XYZ")(.5)
            with self.assertRaises(ValueError):
                video.gyro_integral(gcsv,"XyY")
            gcsv.write_text(gcsv.read_text().replace("M6GA_Z63_R4","camera"))
            with self.assertRaises(ValueError):
                video.gyro_integral(gcsv,"XYZ")


if __name__ == "__main__":
    unittest.main()
