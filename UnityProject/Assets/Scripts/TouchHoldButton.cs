using UnityEngine;
using UnityEngine.EventSystems;
namespace Hoechst
{
    public class TouchHoldButton : MonoBehaviour, IPointerDownHandler, IPointerUpHandler, IPointerExitHandler
    {
        public DrivingController car; public string control;
        public void OnPointerDown(PointerEventData e) { Apply(true); }
        public void OnPointerUp(PointerEventData e) { Apply(false); }
        public void OnPointerExit(PointerEventData e) { Apply(false); }
        void Apply(bool down)
        {
            if (!car) return;
            if (control == "gas") car.SetThrottle(down ? 1 : 0);
            else if (control == "reverse") car.SetThrottle(down ? -1 : 0);
            else if (control == "left") car.SetSteer(down ? -1 : 0);
            else if (control == "right") car.SetSteer(down ? 1 : 0);
            else if (control == "brake") car.SetBrake(down);
        }
    }
}
