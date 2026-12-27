using UnityEngine;
namespace Hoechst
{
    public class FollowCamera : MonoBehaviour
    {
        public Transform target; public Vector3 offset = new Vector3(0, 4.2f, -8.5f); public float smooth = 7f;
        void LateUpdate()
        {
            if (!target) return;
            Vector3 desired = target.TransformPoint(offset);
            transform.position = Vector3.Lerp(transform.position, desired, Time.deltaTime * smooth);
            transform.LookAt(target.position + Vector3.up * 1.15f);
        }
    }
}
